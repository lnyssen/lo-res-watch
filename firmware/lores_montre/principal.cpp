// setup() et loop() de la montre.
#include "config.h"
#include "etat.h"
#include "dessin.h"
#include "ecrans.h"
#include "materiel.h"
#include "reglages.h"
#include "ble.h"
#include "reseau.h"

static bool allume = true;
static uint32_t dernierDessin = 0;
static time_t derniereSeconde = 0;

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
  bleDemarrer();
  reseauDemarrer();
  contact();
}

void loop() {
  uint32_t t = millis();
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
  if (veille != ralenti) { ralenti = veille; materielEconomie(veille); }
  if (allume) {
    // toujours allumé : 20 % de luminosité (10 % était trop faible, essai du 21/12), une image par minute

    time_t s = time(nullptr);
    bool anim = animationEnCours(t);
    bool aRedessiner = anim ? (t - dernierDessin >= 40)                       // ~25 images/s pendant 4 s
                            : (veille ? (s / 60 != derniereSeconde / 60) : (s != derniereSeconde)) || !dernierDessin;
    if (aRedessiner) {
      if (veille) ecranLuminosite(20); else appliquerLuminosite();
      dessinerEcran(t);
      dessinEnvoyer();
      dernierDessin = t ? t : 1; derniereSeconde = s;
    }
  }
  delay(allume && !veille ? 10 : 40);
}
