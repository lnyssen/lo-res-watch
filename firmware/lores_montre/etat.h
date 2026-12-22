// L’état de la montre : réglages (gardés en flash), données reçues, écran courant.
// Les écrans (ecrans.cpp) ne lisent que cet état : ils compilent aussi sur ordinateur.
#pragma once
#include <stdint.h>
#include <time.h>

// ---------- réglages : même forme que compagnon/PROTOCOLE.md ----------
struct Reglages {
  char cadran[12] = "affiche";         // affiche | suisse | grille | lissajous (Casio arty, 22/12)
  char typo[8] = "dm";                 // dm | space | sora
  char accent[8] = "corail";           // corail | violet | bleu | menthe | ambre | rose | aucun (blanc) | perso
  uint32_t accentPerso = 0x8570FF;
  bool secondes = true, meteoCadran = true, notifCadran = true;
  uint8_t lum = 80;                    // %
  bool sons = true, vib = true, aod = false, lever = true;
  uint8_t veille = 8;                  // secondes avant extinction
  bool retourner = true;
  bool ndd = true; uint16_t nddDe = 22 * 60 + 30, nddA = 7 * 60;  // minutes depuis minuit
  char eco[5] = "auto";                // auto | oui | non
  bool reveilActif = true; uint16_t revMin = 7 * 60 + 30; uint8_t jours[7] = {1, 1, 1, 1, 1, 0, 0}; bool repousser = true;
  bool rappel = true; uint16_t rappelMin = 21 * 60; uint8_t seuil = 30;
  uint8_t minutes[8]={1,3,5,10,15,20,30,60};
  char ordre[8] = "24578";
  uint16_t masques = (1u << 1) | (1u << 2) | (1u << 4); // un bit par écran facultatif (lo-fi : notifs, météo, agenda masqués)
  // économie de batterie
  bool nuit = true; uint16_t nuitDe = 23 * 60, nuitA = 7 * 60;   // heures de nuit : réveil seul actif
  bool lumAuto = true;                                           // luminosité baissée après le coucher du soleil
  // propres à la montre (pas dans le JSON de l’appli)
  bool iphone = true, wifi = true;
  bool casio = true;                   // mode Casio : sommeil profond, réveil par bouton (choix de Laurent du 22/12)
};

// ---------- données ----------
#define NB_NOTIFS 8
struct Notif {
  uint32_t uid = 0;
  char app[10] = "";      // MSG, CAL, MAIL…
  char cle[10] = "";      // clé du filtre : msg, cal, mail, tel, whatsapp, colis, insta, autre
  char titre[48] = "";
  char texte[160] = "";
  time_t quand = 0;
  bool lu = false;
};

struct Meteo {
  bool erreur = false;
  bool valide = false;
  bool exemple = true;
  int temp = 7, ressenti = 4, code = 61, vent = 18, dirVent = 225, tmax = 7, tmin = 3;
  float pluie[30] = {0, 0, .2f, .6f, 1.4f, 2.1f, 1.2f, .4f, .1f, 0, 0, 0};
  int tempH[30] = {6, 6, 7, 7, 7, 6, 6, 5, 5, 4, 4, 3};
  time_t maj = 0;
  char ville[32] = "BRUXELLES";
};


#define NB_RDV 12
struct RendezVous {
  time_t debut = 0; bool journee = false;
  char titre[48] = "", lieu[32] = "", agenda[16] = "";
};


struct Minuteur { uint32_t duree = 600, reste = 600; bool marche = false; uint32_t finMs = 0; };
struct Chrono { bool marche = false; uint32_t debutMs = 0, cumul = 0; uint32_t tours[3] = {0, 0, 0}; uint8_t nbTours = 0; };
struct Reveil { bool sonne = false; uint32_t debutMs = 0; uint8_t bips = 0; int dernierJour = -1; uint32_t repousseJusqua = 0; };

enum Ecran : uint8_t { E_CADRAN, E_NOTIFS, E_METEO, E_CIEL, E_AGENDA, E_MINUTEUR, E_RESERVE_6, E_CHRONO, E_REVEIL, E_REGLAGES, NB_ECRANS };

struct Etat {
  Reglages r;
  Notif notifs[NB_NOTIFS]; uint8_t nbNotifs = 0;
  Notif agenda[NB_NOTIFS]; uint8_t nbAgenda = 0;   // notifications du calendrier
  RendezVous rdv[NB_RDV]; uint8_t nbRdv = 0;        // agendas Google / Outlook (iCal), aujourd’hui
  bool agendaRelie = false; time_t agendaMaj = 0;
  bool wifiEchec = false;
  int autonomieMin = -1;
  Meteo meteo;
  Minuteur minuteur; Chrono chrono; Reveil reveil;
  uint8_t batt = 100; bool charge = false;
  bool iphoneRelie = false, macRelie = false, wifiRelie = false;
  bool heureValide = false;
  bool silence = false;                 // montre retournée
  const char *message = nullptr; uint32_t messageT = 0;   // message bref au centre de l’écran (« SILENCE »…)
  Ecran ecran = E_CADRAN; uint8_t pageReglages = 0;
  uint32_t actifJusqua = 0;             // millis : animation pendant 4 s après un geste
  uint32_t dernierContact = 0;
  uint32_t notifImpulsion = 0;
  bool poignetBaisse = false;
  int banniere = -1; uint32_t banniereT = 0;  // index de la notif affichée en haut
  int rappelJour = -1;
};

extern Etat S;

// ---------- règles communes ----------
bool battFaible();
bool economie();
bool aodEffectif();
bool nddActif(const struct tm &t);
bool nuitActive();                 // heures de nuit en cours
bool faitJour();                   // entre le lever et le coucher du soleil (Bruxelles)
uint16_t accent();          // couleur d’accent en RGB565 (blanc si aucune)
const char *nomAccent();
uint32_t millisMontre();    // millis() sur la montre, horloge simulée sur ordinateur
int nbNonLues();
