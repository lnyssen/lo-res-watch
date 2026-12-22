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

static bool allume = true;
static SemaphoreHandle_t reveilEntree;
static void ARDUINO_ISR_ATTR entreeActive() {
  BaseType_t prioritaire=pdFALSE;
  xSemaphoreGiveFromISR(reveilEntree,&prioritaire);
  if (prioritaire) portYIELD_FROM_ISR();
}
static uint32_t dernierDessin = 0;
static time_t derniereSeconde = 0;


// ---------- journal de consommation (22/12) ----------
// Une ligne par minute en mémoire vive (la montre ne redémarre pas quand on la rebranche) : tension,
// pourcentage calculé, jauge de l’AXP2101, secondes d’écran allumé, de Wi-Fi allumé, iPhone relié.
// Le journal s’imprime sur le port série dès que le câble revient, puis sur demande (« j »).
struct LigneJournal { uint32_t minute; int16_t mv; uint8_t pct, jauge, ecranS, wifiS; bool iphone, cable; };
#define NB_JOURNAL 720   // 12 heures
static LigneJournal journal[NB_JOURNAL]; static int nbJournal = 0;
static uint32_t ecranMs = 0, wifiMs = 0, debutMinute = 0;
static void journalImprimer() {
  Serial.printf("journal : %d minutes (minute, mV, %%, jauge %%, écran s, wifi s, iphone, câble)\n", nbJournal);
  for (int i = 0; i < nbJournal; i++) { LigneJournal &l = journal[i]; Serial.printf("J %lu %d %d %d %d %d %d %d\n", (unsigned long)l.minute, l.mv, l.pct, l.jauge, l.ecranS, l.wifiS, l.iphone, l.cable); }
}
static void journalTick(uint32_t t, bool ecran, uint32_t dt) {
  static bool cableAvant = true;
  if (ecran) ecranMs += dt;
  if (WiFi.getMode() != WIFI_OFF) wifiMs += dt;
  if (S.charge && !cableAvant) { delay(1500); journalImprimer(); }   // rebranchée : on vide le journal
  cableAvant = S.charge;
  if (Serial.available() && Serial.read() == 'j') journalImprimer();
  if (t - debutMinute < 60000) return;
  debutMinute = t;
  if (nbJournal == NB_JOURNAL) { memmove(journal, journal + 1, sizeof(LigneJournal) * (NB_JOURNAL - 1)); nbJournal--; }
  LigneJournal &l = journal[nbJournal++];
  l.minute = t / 60000; l.mv = batterieMv(); l.pct = S.batt; l.jauge = (uint8_t)batterieJauge();
  l.ecranS = ecranMs / 1000 > 60 ? 60 : ecranMs / 1000; l.wifiS = wifiMs / 1000 > 60 ? 60 : wifiMs / 1000;
  l.iphone = S.iphoneRelie; l.cable = S.charge; ecranMs = wifiMs = 0;
  Serial.printf("J %lu %d %d %d %d %d %d %d\n", (unsigned long)l.minute, l.mv, l.pct, l.jauge, l.ecranS, l.wifiS, l.iphone, l.cable);
}

void reglagesChanges() { reglagesSauver(); bleReglagesChanges(); }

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
  if (!dessinDemarrer()) Serial.println("Écran : échec de l’initialisation");
  appliquerLuminosite();
  materielDemarrer();
  reveilEntree=xSemaphoreCreateBinary();
  if (reveilEntree) {
    attachInterrupt(TP_INT, entreeActive, FALLING);
    attachInterrupt(BOUTON_BOOT, entreeActive, CHANGE);
    attachInterrupt(BOUTON_PWR, entreeActive, CHANGE);
  }
  bleDemarrer();
  reseauDemarrer();
  contact();
}

void loop() {
  static uint32_t tAvant = millis();
  uint32_t t = millis();
  journalTick(t, allume, t - tAvant); tAvant = t;
  bleTick();
  materielTick(allume);
  vie();

  bool veille = enVeille(t);
  bool voulu = !veille || aodEffectif() || S.reveil.sonne;
  if (voulu != allume) {
    allume = voulu;
    ecranAllumer(allume);

    dernierDessin = 0;
  }
  static bool ralenti = false;
  if (veille != ralenti) { dernierDessin=0; ralenti = veille; materielEconomie(veille); }
  if (allume) {
    // toujours allumé : 20 % de luminosité (10 % était trop faible, essai du 21/12), une image par minute

    time_t s = time(nullptr);
    bool anim = !veille && animationEnCours(t);
    bool aRedessiner = anim ? (t - dernierDessin >= 40)                       // ~25 images/s pendant 4 s
                            : (veille ? (s / 60 != derniereSeconde / 60) : (s != derniereSeconde)) || !dernierDessin;
    if (aRedessiner) {
      if (veille) ecranLuminosite(20); else appliquerLuminosite();
      dessinerEcran(t);
      dessinEnvoyer();
      dernierDessin = t ? t : 1; derniereSeconde = s;
    }
  }
  // En veille, les entrées réveillent la boucle sans attendre le prochain relevé.
  if (veille && !S.reveil.sonne && reveilEntree && digitalRead(TP_INT) == HIGH)
    xSemaphoreTake(reveilEntree,pdMS_TO_TICKS((!S.r.lever || nuitActive()) && !S.minuteur.marche ? 400 : 160));
  else delay(veille ? 40 : 10);
}
