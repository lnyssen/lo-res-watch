#include "materiel.h"
#include "config.h"
#include "etat.h"
#include "ecrans.h"
#include "ble.h"
#include <Wire.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <sys/time.h>
#include <ESP_I2S.h>
#define XPOWERS_CHIP_AXP2101
#include <XPowersLib.h>
#include <SensorQMI8658.hpp>
#include <SensorPCF85063.hpp>
extern "C" {
#include "es8311.h"
}

static XPowersPMU pmu;
static SensorQMI8658 imu;
static SensorPCF85063 rtc;
static I2SClass i2s;
static bool pmuOk = false, imuOk = false, rtcOk = false, sonOk = false;

uint32_t millisMontre() { return millis(); }
void redemarrerMontre() { delay(300); ESP.restart(); }

// ---------- son : ES8311 + ampli, bips en signal carré ----------
#define SON_FREQ 16000
// Le bus I2S n’est ouvert que pendant un bip (diagnostic du 22/12 : il tournait en permanence, horloge de 4 MHz
// vers le codec). À chaque bip, on rouvre le bus et on reconfigure le codec : sans horloge, l’ES8311 perd son réglage
// (22/12 : bus seul rouvert, Laurent n’entendait plus rien).
static es8311_handle_t es = nullptr;
static bool sonOuvrir() {
  i2s.setPins(I2S_BCLK, I2S_LRCK, I2S_DOUT, I2S_DIN, I2S_MCLK);   // même ordre que l’exemple Waveshare 08_ES8311
  if (!i2s.begin(I2S_MODE_STD, SON_FREQ, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) return false;
  if (!es) es = es8311_create(0, ES8311_ADDRRES_0);
  if (!es) { i2s.end(); return false; }
  const es8311_clock_config_t clk = {false, false, true, SON_FREQ * 256, SON_FREQ};
  if (es8311_init(es, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) { i2s.end(); return false; }
  es8311_sample_frequency_config(es, SON_FREQ * 256, SON_FREQ);
  es8311_voice_volume_set(es, 70, nullptr);
  return true;
}
// Repos de l’ES8311 entre deux bips (suite « suspend » d’esp-adf) ; es8311_init le réveille au bip suivant.
static void i2cEcrire(uint8_t adr, uint8_t reg, uint8_t v) { Wire.beginTransmission(adr); Wire.write(reg); Wire.write(v); Wire.endTransmission(); }
static void codecRepos() {
  const uint8_t r[][2] = {{0x32,0x00},{0x17,0x00},{0x0E,0xFF},{0x12,0x02},{0x14,0x00},{0x0D,0xFA},{0x15,0x00},{0x37,0x08},{0x45,0x01}};
  for (auto &x : r) i2cEcrire(0x18, x[0], x[1]);
}
// ES7210 (convertisseur des deux micros, adresse 0x40) : jamais utilisé, mis hors tension logicielle (suite « stop » d’esp-adf)
static void microsRepos() {
  const uint8_t r[][2] = {{0x47,0xFF},{0x48,0xFF},{0x49,0xFF},{0x4A,0xFF},{0x4B,0xFF},{0x4C,0xFF},{0x40,0xC0},{0x01,0x7F},{0x06,0x07}};
  for (auto &x : r) i2cEcrire(0x40, x[0], x[1]);
}
static void sonDemarrer() {
  pinMode(AMPLI_ACTIF, OUTPUT); digitalWrite(AMPLI_ACTIF, LOW);   // ampli coupé hors bip
  sonOk = sonOuvrir();
  if (sonOk) i2s.end();
  codecRepos(); microsRepos();
}
void sonBip(int freq, int ms) {
  if (!sonOk || !sonOuvrir()) return;
  static int16_t bloc[256 * 2];
  memset(bloc, 0, sizeof bloc);
  for (int i = 0; i < 4; i++) i2s.write((uint8_t *)bloc, sizeof bloc);   // ~60 ms de silence : le codec se cale
  digitalWrite(AMPLI_ACTIF, HIGH); delay(10);
  int total = SON_FREQ * ms / 1000, demi = SON_FREQ / (2 * freq), k = 0;
  while (total > 0) {
    int n = total > 256 ? 256 : total;
    for (int i = 0; i < n; i++, k++) { int16_t v = ((k / demi) & 1) ? 6000 : -6000; bloc[2 * i] = bloc[2 * i + 1] = v; }
    i2s.write((uint8_t *)bloc, n * 4); total -= n;
  }
  memset(bloc, 0, sizeof bloc); i2s.write((uint8_t *)bloc, sizeof bloc); i2s.write((uint8_t *)bloc, sizeof bloc);
  digitalWrite(AMPLI_ACTIF, LOW);
  i2s.end();
  codecRepos();
}
void sonSerie(int nb, int freq, int ms, int pause) { for (int i = 0; i < nb; i++) { sonBip(freq, ms); if (i + 1 < nb) delay(pause); } }

// ---------- vibreur ----------
static bool vibOk = false;
static void vibDemarrer() {
  pinMode(MOTEUR, OUTPUT); digitalWrite(MOTEUR, LOW);
  if (pmuOk) { pmu.setALDO3Voltage(MOTEUR_MV); vibOk = pmu.enableALDO3(); }
}
void vibrer(int ms) { if (!vibOk) return; digitalWrite(MOTEUR, HIGH); delay(ms); digitalWrite(MOTEUR, LOW); }
void vibrerSerie(int nb, int ms, int pause) { for (int i = 0; i < nb; i++) { vibrer(ms); if (i + 1 < nb) delay(pause); } }

// ---------- heure ----------
void heureRegler(time_t utc) {
  struct timeval tv = {utc, 0}; settimeofday(&tv, nullptr);
  S.heureValide = true;
  if (rtcOk) { struct tm g; gmtime_r(&utc, &g); rtc.setDateTime(RTC_DateTime(g)); }   // la RTC garde l’heure UTC
}
static void heureDepuisRtc() {
  if (!rtcOk) return;
  RTC_DateTime d = rtc.getDateTime();
  if (d.getYear() < 2025) return;
  struct tm g = {}; g.tm_year = d.getYear() - 1900; g.tm_mon = d.getMonth() - 1; g.tm_mday = d.getDay();
  g.tm_hour = d.getHour(); g.tm_min = d.getMinute(); g.tm_sec = d.getSecond();
  setenv("TZ", "UTC0", 1); tzset(); time_t t = mktime(&g); setenv("TZ", FUSEAU_BRUXELLES, 1); tzset();
  struct timeval tv = {t, 0}; settimeofday(&tv, nullptr); S.heureValide = true;
}

// ---------- tactile FT3168 (lecture directe des registres 0x02 à 0x06) ----------
static bool appui = false; static int tx0, ty0, txd, tyd;
static bool lireToucher(int &x, int &y) {
  Wire.beginTransmission(TP_ADRESSE); Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TP_ADRESSE, 5) != 5) return false;
  uint8_t n = Wire.read(), xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
  if ((n & 0x0F) == 0) return false;
  x = ((xh & 0x0F) << 8) | xl; y = ((yh & 0x0F) << 8) | yl;
  return true;
}
static void tactileTick() {
  // doigt levé seulement après 60 ms sans contact : une lecture manquée au milieu d’un glissé le coupait
  // en deux petits gestes sous le seuil (« je dois remonter deux fois », essai du 21/12)
  static uint32_t vuDernier = 0;
  int x, y; uint32_t t = millis();
  bool doigt = (digitalRead(TP_INT) == LOW || appui) && lireToucher(x, y);
  if (doigt) { if (!appui) { appui = true; tx0 = x; ty0 = y; } txd = x; tyd = y; vuDernier = t; }
  else if (appui && t - vuDernier > 60) {
    appui = false;
    Serial.printf("toucher %d,%d -> %d,%d (dx %d, dy %d) écran %d%s\n", tx0, ty0, txd, tyd, txd - tx0, tyd - ty0, (int)S.ecran, enVeille(millisMontre()) ? " (en veille)" : "");
    toucher(txd, tyd, txd - tx0, tyd - ty0);
  }
}

// ---------- boutons ----------
// 23/12 : la boucle principale ne lisait les boutons qu’entre deux dessins ; pendant le dessin d’un nouvel écran,
// un appui court passait inaperçu (3 appuis vus sur 6). Une petite tâche à part les relève toutes les 15 ms
// (150 ms écran éteint) et compte les appuis ; la boucle les traite ensuite, aucun n’est perdu.
static volatile uint8_t appuisHaut = 0, appuisBas = 0;
static volatile bool ecranAllumeBoutons = true;
static void releveBoutons(void *) {
  bool haut0 = digitalRead(BOUTON_BOOT) == LOW, bas0 = digitalRead(BOUTON_PWR) == HIGH;   // le bouton du réveil ne compte pas
  uint32_t basDepuis = millis();
  for (;;) {
    bool haut = digitalRead(BOUTON_BOOT) == LOW, bas = digitalRead(BOUTON_PWR) == HIGH;
    if (haut && !haut0) appuisHaut++;
    if (bas && !bas0) basDepuis = millis();
    if (!bas && bas0 && millis() - basDepuis < 1500) appuisBas++;   // PWR maintenu 6 s = arrêt matériel, pas un appui
    haut0 = haut; bas0 = bas;
    vTaskDelay(pdMS_TO_TICKS(ecranAllumeBoutons || haut || bas ? 15 : 150));
  }
}
static void boutonsTick(bool allume) {
  static bool lance = false, longFait = true; static uint32_t hautDepuis = 0; static bool hautAvant = false;
  if (!lance) { lance = true; hautAvant = digitalRead(BOUTON_BOOT) == LOW; xTaskCreate(releveBoutons, "boutons", 2048, nullptr, 2, nullptr); }
  ecranAllumeBoutons = allume;
  // Sur la montre, BOOT est le bouton du HAUT et PWR celui du BAS (vérifié par Laurent le 21/12) :
  // haut = écran suivant, bas = retour au cadran (ou repousser le réveil).
  while (appuisBas) { appuisBas--; Serial.println("bouton bas (PWR)"); retourCadran(); }
  while (appuisHaut) { appuisHaut--; Serial.println("bouton haut (BOOT)"); ecranSuivant(); }
  bool haut = digitalRead(BOUTON_BOOT) == LOW; uint32_t t = millis();
  if (haut && !hautAvant) { hautDepuis = t; longFait = false; }
  if (haut && !longFait && t - hautDepuis > 2000) { longFait = true; appuiLongHaut(); }
  hautAvant = haut;
}

// ---------- gestes au poignet (QMI8658) ----------
// Axe Z supposé sortant de l’écran ; IMU_SIGNE_Z = -1 si la montre réagit à l’envers.
#define IMU_SIGNE_Z -1   // vérifié sur la montre le 21/12 : à plat écran vers le haut, +1 éteignait l’écran
static void gestesTick(bool allume) {
  if (!imuOk || (!allume && !S.r.retourner && (!S.r.lever || nuitActive()))) return;
  static uint32_t dernier = 0, basDepuis = 0, faceDessousDepuis = 0, horsVueDepuis = 0; static bool retourne = false;
  uint32_t t = millis(); if (t - dernier < (allume ? 50u : 160u)) return; dernier = t;
  float ax, ay, az; if (!imu.getAccelerometer(ax, ay, az)) return;
  az *= IMU_SIGNE_Z;
  if (fabsf(az) < 0.5f) basDepuis = t;                                   // bras le long du corps : écran vertical
  if (!allume && az > 0.75f && t - basDepuis < 1500 && basDepuis) { basDepuis = 0; leverPoignet(); }
  if (az < -0.8f) { if (!faceDessousDepuis) faceDessousDepuis = t; if (!retourne && t - faceDessousDepuis > 1000) { retourne = true; retourner(); } }
  else { faceDessousDepuis = 0; retourne = false; }
  // Poignet baissé : écran au-delà de la verticale (penché vers le sol) au moins 2,5 s, et pas touchée depuis 8 s.
  // (21/12 : avec « az < 0,15 », 1,5 s et 3 s, la montre tenue droite dans la main s’éteignait au milieu des réglages.)
  bool toucheeRecemment = millisMontre() - S.dernierContact < 8000;
  if (allume && az < -0.1f && !toucheeRecemment) { if (!horsVueDepuis) horsVueDepuis = t; if (t - horsVueDepuis > 2500) { if (!S.poignetBaisse) Serial.println("poignet baissé : veille"); S.poignetBaisse = true; } } else horsVueDepuis = 0;
}

// ---------- batterie ----------
// La jauge de l’AXP2101 n’a pas la courbe de cette batterie (22/12 : 16 % affichés à 3,95 V, alors qu’une
// batterie lithium à 3,95 V est aux trois quarts). On calcule le pourcentage depuis la tension, moyennée
// sur une minute, avec la courbe d’une batterie lithium-ion 3,7 V au repos. La jauge reste dans le journal.
int batterieMv() { return pmuOk ? pmu.getBattVoltage() : -1; }
int batterieJauge() { return pmuOk ? pmu.getBatteryPercent() : -1; }
static int pourcentDepuisMv(int mv) {
  static const int16_t T[][2] = {{4150,100},{4080,95},{4000,88},{3950,80},{3900,72},{3850,63},{3800,53},
                                 {3760,43},{3730,35},{3700,27},{3680,20},{3650,14},{3600,8},{3500,3},{3400,0}};
  if (mv >= T[0][0]) return 100;
  for (int i = 1; i < 15; i++) if (mv >= T[i][0])
    return T[i][1] + (T[i-1][1] - T[i][1]) * (mv - T[i][0]) / (T[i-1][0] - T[i][0]);
  return 0;
}
bool pmuPresente() { return pmuOk; }
bool batterieEnCharge() { return pmuOk && (pmu.isCharging() || pmu.isVbusIn()); }
// 23/12 : « 0 puis 100 ». En charge, la tension monte de 0,2 à 0,4 V au-dessus de la tension au repos :
// la courbe ci-dessus annonçait 100 % au bout d’une demi-heure, batterie presque vide. Désormais :
// - sur batterie : la tension au repos, et le chiffre ne remonte jamais (gardé à travers le sommeil profond) ;
// - en charge : le dernier chiffre sur batterie, plus ce que la jauge de l’AXP2101 a gagné depuis le branchement,
//   99 % au plus tant que la charge n’est pas finie, 100 % quand elle l’est.
RTC_DATA_ATTR static int8_t battMemo = -1;
static void batterieTick() {
  static uint32_t dernier = 0; if (!pmuOk || (dernier && millis() - dernier < 5000u)) return; dernier = millis();
  bool vbus = pmu.isVbusIn(), c = pmu.isCharging() || vbus;
  int mv = pmu.getBattVoltage(); if (mv < 3000 || mv > 4500) return;
  static float moyenne = 0; static bool cAvant = false; static int jaugeBranchement = -1, baseBranchement = 0;
  if (!moyenne || c != cAvant) moyenne = mv; else moyenne += (mv - moyenne) / 12.0f;   // ~1 min à 5 s par relevé
  if (c && !cAvant) { jaugeBranchement = pmu.getBatteryPercent(); baseBranchement = battMemo >= 0 ? battMemo : jaugeBranchement; }   // pas S.batt : 100 au démarrage ; la jauge de l’AXP est juste en charge
  if (!c && cAvant) battMemo = -1;   // débranchée : on repart de la tension au repos
  cAvant = c;
  int p;
  if (c) {
    if (jaugeBranchement < 0) { jaugeBranchement = pmu.getBatteryPercent(); baseBranchement = battMemo >= 0 ? battMemo : jaugeBranchement; }
    p = baseBranchement + max(0, pmu.getBatteryPercent() - jaugeBranchement);
    p = vbus && !pmu.isCharging() ? 100 : min(p, 99);
    if (p < S.batt && S.charge) p = S.batt;   // en charge, ne redescend pas
  } else {
    jaugeBranchement = -1;
    p = pourcentDepuisMv((int)moyenne + 30);   // + 30 mV : l’écran allumé fait baisser la tension
    if (battMemo >= 0 && p > battMemo) p = battMemo;   // la tension remonte un peu quand l’écran s’éteint
  }
  battMemo = p;
  static int initial = -1;
  static uint32_t debut = 0;
  if (c || initial < 0 || p > initial) {
    initial = c ? -1 : p; debut = millis(); S.autonomieMin = -1;
  } else if (millis()-debut >= 3600000 && initial-p >= 3) {
    S.autonomieMin = int((millis()-debut)/60000.0 * p / (initial-p));
  }
  if (abs(p - S.batt) >= 1 || c != S.charge) { S.batt = p; S.charge = c; bleEtatChange(); }
}

void materielDemarrer() {
  static bool fait = false; if (fait) return; fait = true;   // déjà lancé par un relevé horaire
  gpio_hold_dis((gpio_num_t)TP_RESET);
  pinMode(BOUTON_BOOT, INPUT_PULLUP); pinMode(BOUTON_PWR, INPUT); pinMode(TP_INT, INPUT_PULLUP);
  pinMode(TP_RESET, OUTPUT); digitalWrite(TP_RESET, LOW); delay(10); digitalWrite(TP_RESET, HIGH); delay(50);
  Wire.begin(I2C_SDA, I2C_SCL);
  // toucher FT3168 en mode « monitor » (registre 0xA5 = 1) : balayage ralenti tant qu’on ne touche pas.
  // C’est ce que fait le pilote de Waveshare (Arduino_FT3x68) au démarrage ; notre code ne le faisait pas.
  Wire.beginTransmission(TP_ADRESSE); Wire.write(0xA5); Wire.write(0x01); Wire.endTransmission();
  pmuOk = pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, I2C_SDA, I2C_SCL);
  if (pmuOk) {
    pmu.enableBattDetection(); pmu.enableBattVoltageMeasure(); pmu.enableVbusVoltageMeasure(); pmu.disableSystemVoltageMeasure();
    // Sorties de l’AXP2101 (schéma Waveshare V1.0, lu le 23/12) : DCDC1 = 3,3 V de tout (processeur, écran, toucher, IMU,
    // codec, ampli, carte SD) ; ALDO1 = A3V3 (partie analogique du codec et des micros) ; ALDO2 = DSI_PWR_EN de l’écran ;
    // ALDO3 = vibreur ; RTCLDO = horloge. DCDC2 à 4, ALDO4, BLDO1-2, DLDO1-2 et CPUSLDO ne sont reliés à rien : coupés.
    pmu.disableDC2(); pmu.disableDC3(); pmu.disableDC4(); pmu.disableALDO4(); pmu.disableBLDO1(); pmu.disableBLDO2();
    pmu.disableDLDO1(); pmu.disableDLDO2(); pmu.disableCPUSLDO();
    pmu.enableALDO2();   // coupée pendant le sommeil profond
  }
  imuOk = imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS, I2C_SDA, I2C_SCL);
  if (imuOk) { imu.configAccelerometer(SensorQMI8658::ACC_RANGE_2G, SensorQMI8658::ACC_ODR_31_25Hz); imu.enableAccelerometer(); }
  rtcOk = rtc.begin(Wire, I2C_SDA, I2C_SCL);
  setenv("TZ", FUSEAU_BRUXELLES, 1); tzset();
  heureDepuisRtc();
  sonDemarrer(); vibDemarrer();
  Serial.printf("PMU %d, IMU %d, RTC %d, son %d, vibreur %d\n", pmuOk, imuOk, rtcOk, sonOk, vibOk);
  if (pmuOk) Serial.printf("batterie %d mV, jauge AXP %d %%, charge %d, rails DC1 %d DC2 %d DC3 %d DC4 %d DC5 %d ALDO %d%d%d%d BLDO %d%d DLDO %d%d CPUS %d\n",
      pmu.getBattVoltage(), pmu.getBatteryPercent(), pmu.isCharging(), pmu.isEnableDC1(), pmu.isEnableDC2(), pmu.isEnableDC3(), pmu.isEnableDC4(), pmu.isEnableDC5(),
      pmu.isEnableALDO1(), pmu.isEnableALDO2(), pmu.isEnableALDO3(), pmu.isEnableALDO4(), pmu.isEnableBLDO1(), pmu.isEnableBLDO2(), pmu.isEnableDLDO1(), pmu.isEnableDLDO2(), pmu.isEnableCPUSLDO());
  batterieTick();
}
void materielTick(bool allume) { tactileTick(); boutonsTick(allume); gestesTick(!enVeille(millisMontre())); batterieTick(); }
#ifdef LORES_ECONOME
// Construction PlatformIO avec gestion d’énergie (firmware/pio) : ESP-IDF règle lui-même la fréquence
// (160 MHz quand il y a du travail, 40 MHz sinon) et endort le processeur entre deux événements, Bluetooth
// compris. Pas de sommeil léger sur câble : le port USB s’arrêterait.
#include <esp_pm.h>
void materielEconomie(bool veille) {
  // 24/12 : sans verrou, ESP-IDF laissait le processeur à 40 MHz et en sommeil léger même écran allumé :
  // dessiner un écran prenait plusieurs fois plus de temps (« ça avance mais lentement »).
  // Écran allumé : pleine vitesse et pas de sommeil léger ; écran éteint : 40 MHz et sommeil léger.
  static esp_pm_lock_handle_t vite = nullptr, eveil = nullptr; static int verrou = 0;
  if (!vite) { esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "ecran", &vite); esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "ecran2", &eveil); }
  if (!veille && !verrou && vite) { esp_pm_lock_acquire(vite); esp_pm_lock_acquire(eveil); verrou = 1; }
  if (veille && verrou && vite) { esp_pm_lock_release(vite); esp_pm_lock_release(eveil); verrou = 0; }
  static int avant = -1; int dormir = !S.charge;
  if (dormir == avant) return; avant = dormir;
  esp_pm_config_t pm = {}; pm.max_freq_mhz = 240; pm.min_freq_mhz = 40; pm.light_sleep_enable = dormir;   // 240 MHz écran allumé (24/12)
  esp_err_t e = esp_pm_configure(&pm);
  Serial.printf("gestion d’énergie : sommeil léger %s (%d)\n", dormir ? "oui" : "non", (int)e);
}
#else
void materielEconomie(bool veille) { setCpuFrequencyMhz(veille ? 80 : 160); }   // 160 MHz suffit à l’écran (22/12)
#endif

// ---------- sommeil léger (banc d’essai du 22/12) ----------
// Pas utilisable avec le Bluetooth allumé : le cœur Arduino est compilé sans « modem sleep » du Bluetooth.
// Mode Casio : tout s’éteint sauf l’horloge. Réveil par l’un des deux boutons, ou à l’heure du réveil.
// Au réveil la montre redémarre (≈ 0,5 s) et reprend l’heure du RTC.
void materielSommeilProfond(uint32_t secondes) {
  Wire.beginTransmission(TP_ADRESSE); Wire.write(0xA5); Wire.write(0x03); Wire.endTransmission();   // toucher en hibernation
  if (imuOk) { imu.disableAccelerometer(); imu.powerDown(); }
  digitalWrite(AMPLI_ACTIF, LOW);
  codecRepos();
  if (pmuOk) { pmu.disableALDO2(); pmu.disableALDO3(); }   // alimentation de l’écran (DSI_PWR_EN) et vibreur, rallumés au réveil
  // 24/12 : le réveil « sur niveau » du sommeil léger (toucher, boutons) restait armé ; le toucher en hibernation
  // tient sa ligne INT basse et réveillait la montre 2 s après chaque endormissement, en boucle, jusqu’à vider la batterie.
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (int b : {TP_INT, BOUTON_BOOT, BOUTON_PWR}) { detachInterrupt(b); gpio_wakeup_disable((gpio_num_t)b); }
  gpio_hold_en((gpio_num_t)TP_RESET); gpio_deep_sleep_hold_en();   // le toucher reste en hibernation (pas de reset parasite)
  esp_sleep_enable_ext0_wakeup((gpio_num_t)BOUTON_PWR, 1);                     // bouton du bas : haut quand on appuie
  rtc_gpio_pullup_en((gpio_num_t)BOUTON_BOOT); rtc_gpio_pulldown_dis((gpio_num_t)BOUTON_BOOT);
  esp_sleep_enable_ext1_wakeup(1ULL << BOUTON_BOOT, ESP_EXT1_WAKEUP_ANY_LOW);   // bouton du haut : bas quand on appuie
  if (secondes) esp_sleep_enable_timer_wakeup((uint64_t)secondes * 1000000ULL);
  Serial.printf("mode Casio : sommeil profond (réveil programmé dans %lu s)\n", (unsigned long)secondes); Serial.flush();
  esp_deep_sleep_start();
}
void materielDormir(uint32_t ms) {
  Serial.flush();
  esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000);
  // minuterie seule : un réveil par niveau sur les broches remplacerait leurs interruptions sur front
  esp_light_sleep_start();
}
