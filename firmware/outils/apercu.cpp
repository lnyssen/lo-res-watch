// Aperçu sur ordinateur : dessine chaque écran du firmware avec le même code que la
// montre et l’écrit en image PPM (convertie en PNG par apercu.sh).
// g++ -DLORES_HOTE -I../lores_montre apercu.cpp ../lores_montre/ecrans.cpp ../lores_montre/dessin.cpp
#include "ecrans.h"
#include "dessin.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern uint16_t *fb;
static uint32_t horloge = 100000;
uint32_t millisMontre() { return horloge; }
void sonBip(int, int) {}
void sonSerie(int, int, int, int) {}
void vibrer(int) {}
void vibrerSerie(int, int, int) {}
void reglagesChanges() {}
void redemarrerMontre() {}
void meteoDemander() {}
const char *reseauNom(int i) { static const char *N[] = {"Maison", "Boulot", "", "", "Mon iPhone"}; return i >= 0 && i < 5 ? N[i] : ""; }
int reseauChoix() { return -1; }
void reseauChoisir(int) {}
int reseauSuivant() { return 0; }
int reseauActuel() { return 0; }

static void ecrire(const char *nom) {
  FILE *f = fopen(nom, "wb");
  fprintf(f, "P6\n%d %d\n255\n", LCD_W, LCD_H);
  for (int i = 0; i < LCD_W * LCD_H; i++) {
    uint16_t c = fb[i];
    unsigned char p[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31)};
    fwrite(p, 1, 3, f);
  }
  fclose(f);
}
static Notif notif(const char *app, const char *cle, const char *titre, const char *texte, int ilya) {
  Notif n; strcpy(n.app, app); strcpy(n.cle, cle); strcpy(n.titre, titre); strcpy(n.texte, texte); n.quand = time(nullptr) - ilya * 60; return n;
}

int main(int argc, char **argv) {
  const char *dossier = argc > 1 ? argv[1] : ".";
  setenv("TZ", FUSEAU_BRUXELLES, 1); tzset();
  dessinDemarrer();
  S.heureValide = true; S.batt = 78; S.iphoneRelie = true; S.wifiRelie = true;
  S.meteo.valide = true; S.meteo.exemple = false; S.meteo.maj = time(nullptr) - 12 * 60;
  S.notifs[0] = notif("CAL", "cal", "Réunion studio", "Dans 15 minutes, salle 2.", 38);
  S.notifs[1] = notif("COLIS", "colis", "Livraison en cours", "Ton colis arrive aujourd’hui avant 18 h.", 52);
  S.nbNotifs = 2;
  S.agenda[0] = notif("CAL", "cal", "Réunion studio", "Dans 15 minutes, salle 2.", 38); S.nbAgenda = 1;
  { const char *T[][3] = {{"Café avec Sophie", "Flagey", "Perso"}, {"Réunion studio", "Salle 2", "Calendrier"}, {"Appel imprimerie", "", "Magasin"}, {"Cinéma avec Marc", "Vendôme", "Famille"}};
    const int Hh[] = {9 * 60 + 30, 14 * 60 + 30, 16 * 60, 19 * 60 + 30};
    time_t q = time(nullptr); struct tm t; localtime_r(&q, &t);
    for (int i = 0; i < 4; i++) { t.tm_hour = Hh[i] / 60; t.tm_min = Hh[i] % 60; t.tm_sec = 0; S.rdv[i + 1].debut = mktime(&t);
      strcpy(S.rdv[i + 1].titre, T[i][0]); strcpy(S.rdv[i + 1].lieu, T[i][1]); strcpy(S.rdv[i + 1].agenda, T[i][2]); }
    S.rdv[0].journee = true; strcpy(S.rdv[0].titre, "Anniversaire de Julie"); strcpy(S.rdv[0].agenda, "Famille");
    S.nbRdv = 5; S.agendaRelie = true; S.agendaMaj = q - 4 * 60; }
  S.chrono.cumul = 83400; S.chrono.nbTours = 2; S.chrono.tours[0] = 61200; S.chrono.tours[1] = 30100;

  char nom[256];
  const char *cadrans[] = {"affiche", "suisse", "grille", "lissajous"};
  for (auto c : cadrans) {
    strcpy(S.r.cadran, c); S.ecran = E_CADRAN; contact();
    dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/cadran-%s.ppm", dossier, c); ecrire(nom);
  }
  strcpy(S.r.cadran, "affiche");
  const char *noms[] = {"cadran", "notifications", "meteo", "ciel", "agenda", "minuteur", "", "chrono", "reveil", "reglages"};
  for (int e = 1; e < NB_ECRANS; e++) {
    if (e==E_RESERVE_6) continue;
    S.ecran = (Ecran)e; contact(); S.notifs[0].lu = S.notifs[1].lu = false;
    dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/%02d-%s.ppm", dossier, e + 1, noms[e]); ecrire(nom);
  }
  // accent violet, économie, toujours allumé, bannière, batterie faible
  strcpy(S.r.accent, "violet"); S.ecran = E_CADRAN; contact();
  dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/cadran-accent-violet.ppm", dossier); ecrire(nom);
  Notif n = notif("MSG", "msg", "Marc", "On se retrouve à 19 h devant le cinéma ?", 0);
  S.r.ndd = false; nouvelleNotif(n, false);
  dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/banniere.ppm", dossier); ecrire(nom);
  S.banniere = -1; S.notifImpulsion = 0; strcpy(S.r.accent, "aucun");
  S.batt = 14; contact(); dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/economie-batterie-faible.ppm", dossier); ecrire(nom);
  S.batt = 78; S.r.aod = true; S.poignetBaisse = true; dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/toujours-allume.ppm", dossier); ecrire(nom);
  // états en mouvement : réveil qui sonne, message « Appli : 3 min »
  S.r.aod = false; S.poignetBaisse = false; strcpy(S.r.accent, "corail"); S.ecran = E_CADRAN; contact();
  S.reveil.sonne = true; dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/reveil-sonne.ppm", dossier); ecrire(nom);
  S.reveil.sonne = false; S.message = "Appli : 3 min"; S.messageT = millisMontre(); contact();
  dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/message-appli.ppm", dossier); ecrire(nom);
  printf("aperçus écrits dans %s\n", dossier);
  return 0;
}
