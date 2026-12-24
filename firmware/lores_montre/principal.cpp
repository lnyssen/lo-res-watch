// setup() et loop() de la montre.
#include "config.h"
#include "etat.h"
#include "dessin.h"
#include "ecrans.h"
#include "materiel.h"
#include "reglages.h"
#include "ble.h"
#include "reseau.h"
#include <WiFi.h>
#include <esp_sleep.h>
#include <Preferences.h>

static bool allume = true;
static SemaphoreHandle_t reveilEntree;
static void ARDUINO_ISR_ATTR entreeActive() {
  BaseType_t prioritaire=pdFALSE;
  xSemaphoreGiveFromISR(reveilEntree,&prioritaire);
  if (prioritaire) portYIELD_FROM_ISR();
}
#ifdef LORES_ECONOME
#include <driver/gpio.h>
#include <esp_sleep.h>
// Construction économe : le processeur dort entre deux relevés, et seules des interruptions « sur niveau »
// peuvent le réveiller. Chacune se coupe elle-même dès qu’elle a sonné (sinon elle sonnerait sans fin tant
// qu’on appuie) ; la boucle la réarme quand la broche est revenue au repos.
static const uint8_t brochesEntree[3] = {TP_INT, BOUTON_BOOT, BOUTON_PWR};
static const uint8_t niveauActif[3] = {LOW, LOW, HIGH};
static void ARDUINO_ISR_ATTR entreeNiveau(void *arg) {
  gpio_intr_disable((gpio_num_t)(uintptr_t)arg);
  entreeActive();
}
static void entreesArmer() {
  for (int i = 0; i < 3; i++) {
    attachInterruptArg(brochesEntree[i], entreeNiveau, (void *)(uintptr_t)brochesEntree[i], niveauActif[i] == LOW ? ONLOW : ONHIGH);
    gpio_wakeup_enable((gpio_num_t)brochesEntree[i], niveauActif[i] == LOW ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
}
static void entreesRearmer() {
  for (int i = 0; i < 3; i++)
    if (digitalRead(brochesEntree[i]) != niveauActif[i]) gpio_intr_enable((gpio_num_t)brochesEntree[i]);
}
#endif
static uint32_t dernierDessin = 0;
static time_t derniereSeconde = 0;


// ---------- journal de consommation (22/12) ----------
// Une ligne par minute en mémoire vive (la montre ne redémarre pas quand on la rebranche) : tension,
// pourcentage calculé, jauge de l’AXP2101, secondes d’écran allumé, de Wi-Fi allumé, iPhone relié.
// Le journal s’imprime sur le port série dès que le câble revient, puis sur demande (« j »).
struct LigneJournal { uint32_t minute; int16_t mv; uint8_t pct, jauge, ecranS, wifiS, allumages; int8_t phase; bool iphone, cable; };
#define NB_JOURNAL 720   // 12 heures
static LigneJournal journal[NB_JOURNAL]; static int nbJournal = 0;
static uint32_t ecranMs = 0, wifiMs = 0, debutMinute = 0, allumages = 0;
// ---------- banc d’essai (diagnostic du 22/12) ----------
// « b » sur le port série arme le banc ; il démarre quand on débranche le câble, une phase après l’autre :
// 1 écran éteint, Bluetooth relié (20 min) · 2 écran allumé à 80 % sur le cadran (15 min)
// 3 toujours allumé à 20 % (20 min) · 4 Bluetooth coupé, processeur en sommeil léger (jusqu’au rebranchement).
// La pente de la tension dans chaque phase donne la consommation de chaque poste.
// Mode Casio : la mémoire normale s’efface à chaque sommeil profond ; ce petit journal (heure, mV à chaque réveil)
// vit dans la mémoire de l’horloge et survit. « c » sur le port série l’affiche.
struct LigneCasio { uint32_t quand; int16_t mv; uint8_t cause; };
RTC_DATA_ATTR static LigneCasio journalCasio[192]; RTC_DATA_ATTR static int nbCasio = 0;
// 23/12 : la batterie s’est vidée la nuit et la mémoire de l’horloge s’est effacée avec elle.
// Le journal est donc aussi recopié en mémoire flash, et relu au démarrage s’il a disparu.
static void casioSauver() {
  Preferences p; if (!p.begin("journal", false)) return;
  p.putInt("n", nbCasio); p.putBytes("l", journalCasio, sizeof(LigneCasio) * nbCasio); p.end();
}
static void casioRelire() {
  if (nbCasio) return;
  Preferences p; if (!p.begin("journal", true)) return;
  int n = p.getInt("n", 0); if (n > 0 && n <= 192 && p.getBytes("l", journalCasio, sizeof(LigneCasio) * n) == sizeof(LigneCasio) * n) nbCasio = n;
  p.end();
}
static void casioNoter(uint8_t cause) {
  if (nbCasio == 192) { memmove(journalCasio, journalCasio + 1, sizeof(LigneCasio) * 191); nbCasio--; }
  journalCasio[nbCasio++] = {(uint32_t)time(nullptr), (int16_t)batterieMv(), cause};
  casioSauver();
}
// Sommeil profond. Sans réveil programmé dans l’heure, la montre se réveille quand même tous les quarts d’heure,
// note la tension sans allumer l’écran et se rendort : on voit ainsi la pente de la batterie la nuit.
RTC_DATA_ATTR static bool mesureSeule = false;
static void dormirProfond() {
  uint32_t s = secondesAvantReveil();
  mesureSeule = !s || s > 900; if (mesureSeule) s = 900;   // un relevé tous les quarts d’heure
  materielSommeilProfond(s);
}
static void casioImprimer() {
  Serial.printf("journal Casio : %d réveils (heure unix, mV, cause)\n", nbCasio);
  for (int i = 0; i < nbCasio; i++) Serial.printf("C %lu %d %d\n", (unsigned long)journalCasio[i].quand, journalCasio[i].mv, journalCasio[i].cause);
}
static int banc = -1; static uint32_t bancDebut = 0; static bool aodAvant = false, wifiAvant = true;
static int bancPhase(uint32_t t) {
  if (banc < 1) return banc < 0 ? 0 : -1;
  uint32_t m = (t - bancDebut) / 60000;
  return m < 20 ? 1 : m < 35 ? 2 : m < 55 ? 3 : 4;
}
static void journalImprimer() {
  Serial.printf("journal : %d minutes (minute, mV, %%, jauge %%, écran s, wifi s, allumages, phase, iphone, câble)\n", nbJournal);
  for (int i = 0; i < nbJournal; i++) { LigneJournal &l = journal[i]; Serial.printf("J %lu %d %d %d %d %d %d %d %d %d\n", (unsigned long)l.minute, l.mv, l.pct, l.jauge, l.ecranS, l.wifiS, l.allumages, l.phase, l.iphone, l.cable); }
}
static void journalTick(uint32_t t, bool ecran, uint32_t dt) {
  static bool cableAvant = true;
  if (ecran) ecranMs += dt;
  if (WiFi.getMode() != WIFI_OFF) wifiMs += dt;
  if (S.charge && !cableAvant) { delay(1500); journalImprimer(); casioImprimer(); }   // rebranchée : on vide le journal
  cableAvant = S.charge;
  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'j') { journalImprimer(); journalCycle(); Serial.printf("réglages : casio %d, toujours allumé %d, veille %d s, luminosité %d\n", S.r.casio, S.r.aod, S.r.veille, S.r.lum); }
    if (c == 'b') { banc = 0; Serial.println("banc armé : il démarre quand on débranche le câble"); }
    if (c == 's') { sonSerie(3, 1000, 300, 300); Serial.println("bip"); }
    if (c == 'r') ESP.restart();
    if (c == 'c') casioImprimer();
  }
  if (banc == 0 && !S.charge) { banc = 1; bancDebut = t; aodAvant = S.r.aod; wifiAvant = S.r.wifi; S.r.wifi = false; S.r.aod = false; Serial.println("banc : phase 1"); }
  if (banc >= 1 && S.charge) { banc = -1; S.r.aod = aodAvant; S.r.wifi = wifiAvant; Serial.println("banc terminé (câble rebranché) ; « r » pour redémarrer"); }
  if (t - debutMinute < 60000) return;
  debutMinute = t;
  if (nbJournal == NB_JOURNAL) { memmove(journal, journal + 1, sizeof(LigneJournal) * (NB_JOURNAL - 1)); nbJournal--; }
  LigneJournal &l = journal[nbJournal++];
  l.minute = t / 60000; l.mv = batterieMv(); l.pct = S.batt; l.jauge = (uint8_t)batterieJauge();
  l.ecranS = ecranMs / 1000 > 60 ? 60 : ecranMs / 1000; l.wifiS = wifiMs / 1000 > 60 ? 60 : wifiMs / 1000;
  l.allumages = allumages > 255 ? 255 : allumages; l.phase = banc >= 1 ? bancPhase(t) : 0;
  l.iphone = S.iphoneRelie; l.cable = S.charge; ecranMs = wifiMs = allumages = 0;
  Serial.printf("J %lu %d %d %d %d %d %d %d %d %d\n", (unsigned long)l.minute, l.mv, l.pct, l.jauge, l.ecranS, l.wifiS, l.allumages, l.phase, l.iphone, l.cable);
}

// Mode Casio : les radios ne démarrent pas. Bouton du haut maintenu 2 s = Bluetooth ouvert 3 min pour l’appli.
static bool radiosLancees = false, casioAuDemarrage = false; static uint32_t appliJusqua = 0;
void appuiLongHaut() {
  if (!S.r.casio) return;
  if (!radiosLancees) { bleDemarrer(); radiosLancees = true; }
  appliJusqua = millis() + 180000; contact();
  S.message = "Appli : 3 min"; S.messageT = millisMontre();
}
// quitter le mode Casio (sur la montre ou depuis l’appli) : on redémarre pour rallumer le Bluetooth et le Wi-Fi
void reglagesChanges() { reglagesSauver(); bleReglagesChanges(); if (casioAuDemarrage && !S.r.casio) redemarrerMontre(); }

static void appliquerLuminosite() {
  uint8_t l = S.r.lum;
  if (economie() && l > 40) l = 40;
  // pas de capteur de lumière sur la carte : après le coucher du soleil, un tiers de la luminosité réglée
  if (S.r.lumAuto && !faitJour()) l = l / 3 < 10 ? 10 : l / 3;
  if (nuitActive() && l > 20) l = 20;
  ecranLuminosite(l);
}

void setup() {
  Serial.begin(115200);
  Serial.println("Lo-Res " LORES_VERSION);
  reglagesCharger();
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_TIMER && mesureSeule && S.r.casio) {   // relevé horaire : écran éteint
    materielDemarrer(); casioRelire(); casioNoter(4);
    if (!(pmuPresente() && batterieEnCharge())) { dormirProfond(); }
  }
  materielDemarrer();   // avant l’écran : rallume son alimentation (ALDO2), coupée pendant le sommeil
  if (!dessinDemarrer()) Serial.println("Écran : échec de l’initialisation");
  appliquerLuminosite();
  reveilEntree=xSemaphoreCreateBinary();
  if (reveilEntree) {
#ifdef LORES_ECONOME
    entreesArmer();
#else
    attachInterrupt(TP_INT, entreeActive, FALLING);
    attachInterrupt(BOUTON_BOOT, entreeActive, CHANGE);
    attachInterrupt(BOUTON_PWR, entreeActive, CHANGE);
#endif
  }
  casioAuDemarrage = S.r.casio;
  if (!S.r.casio) { bleDemarrer(); reseauDemarrer(); radiosLancees = true; }
  else {
    casioRelire();
    // cause : 2 et 3 = boutons, 4 = minuterie ; 100 + raison = démarrage complet (101 = mise sous tension, 109 = batterie trop faible…)
    uint8_t c = cause != ESP_SLEEP_WAKEUP_UNDEFINED ? (uint8_t)cause : (uint8_t)(100 + (int)esp_reset_reason());
    Serial.printf("mode Casio (réveil %d)\n", c); casioNoter(c);
  }
  contact();
}

void loop() {
  static uint32_t tAvant = millis();
  uint32_t t = millis();
  journalTick(t, allume, t - tAvant); tAvant = t;
  bleTick();
  materielTick(allume);
  vie();

  int phase = banc >= 1 ? bancPhase(t) : 0;
  if (phase == 2) { contact(); if (S.ecran != E_CADRAN) retourCadran(); }
  if (phase == 3) S.r.aod = true;
  if (phase == 4) { S.r.aod = false; bleCouper(); }
  bool veille = enVeille(t);
  if (S.r.casio && veille && !aodEffectif() && !S.charge && banc < 1 && !S.reveil.sonne && !S.reveil.repousseJusqua &&
      !S.minuteur.marche && !S.chrono.marche && (int32_t)(millis() - appliJusqua) >= 0) {
    casioNoter(99);   // 99 = endormissement
    ecranAllumer(false); dormirProfond();
  }
  bool voulu = !veille || aodEffectif() || S.reveil.sonne;   // toujours allumé possible en option (22/12)
  if (voulu != allume) {
    allume = voulu;
    if (allume && !veille) allumages++;
    ecranAllumer(allume);

    dernierDessin = 0;
  }
  static bool ralenti = false;
  if (veille != ralenti) { dernierDessin=0; ralenti = veille; materielEconomie(veille); bleEcran(!veille); }
#ifdef LORES_ECONOME
  materielEconomie(veille);   // suit le câble : sommeil léger seulement sur batterie
#endif
  if (allume) {
    // toujours allumé : 20 % de luminosité (10 % était trop faible, essai du 21/12), une image par minute

    time_t s = time(nullptr);
    bool anim = !veille && animationEnCours(t);
    bool aRedessiner = anim ? (t - dernierDessin >= 40)                       // ~25 images/s pendant 4 s
                            : (veille ? (s / 60 != derniereSeconde / 60) : (s != derniereSeconde)) || !dernierDessin;
    // 24/12 : après un appui ou un toucher, redessiner tout de suite (avant, le nouvel écran attendait la seconde suivante)
    static uint32_t contactDessine = 0;
    if (S.dernierContact != contactDessine) { aRedessiner = true; contactDessine = S.dernierContact; }
    if (aRedessiner) {
      uint32_t t0 = millis();
      ecranRepos(veille);
      if (veille) ecranLuminosite(20); else if (phase == 2) ecranLuminosite(80); else appliquerLuminosite();
      dessinerEcran(t);
      dessinEnvoyer();
      if (!veille && millis() - t0 > 30) Serial.printf("dessin : %lu ms\n", (unsigned long)(millis() - t0));
      dernierDessin = t ? t : 1; derniereSeconde = s;
    }
  }
  if (phase == 4 && veille && !S.charge) { materielDormir(1000); return; }
  // En veille, les entrées réveillent la boucle sans attendre le prochain relevé.
  if (veille && !S.reveil.sonne && reveilEntree && digitalRead(TP_INT) == HIGH)
#ifdef LORES_ECONOME
    // toucher et boutons réveillent par interruption ; ce relevé ne sert plus qu’au geste du poignet
    { entreesRearmer(); xSemaphoreTake(reveilEntree,pdMS_TO_TICKS(S.r.lever && !nuitActive() ? 200 : 1000)); }   // sommeil léger entre deux relevés du toucher et des boutons
#else
    xSemaphoreTake(reveilEntree,pdMS_TO_TICKS((!S.r.lever || nuitActive()) && !S.minuteur.marche ? 400 : 160));
#endif
  else delay(veille ? 40 : 10);
}
