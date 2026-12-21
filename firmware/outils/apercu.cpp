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
void amsCommande(uint8_t) {}
void reglagesChanges() {}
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
  { const char *A[][4] = {{"Flagey", "81", "Montgomery", "MONTGOMERY"}, {"Flagey", "38", "Gare Centrale", "GARE CENTRALE"}, {"Germoir", "8", "Louise", "LOUISE"}, {"Vanne", "93", "Stade", "STADE"}};
    const int M[][3] = {{4, 11, 19}, {7, 22, -1}, {1, 9, 17}, {13, -1, -1}}; const int marche[] = {5, 5, 8, 3};
    for (int i = 0; i < 4; i++) {
      strcpy(S.arrets[i].arret, A[i][0]); strcpy(S.arrets[i].ligne, A[i][1]); strcpy(S.arrets[i].sens, A[i][2]); S.arrets[i].marche = marche[i];
      S.trams[i].valide = true; strcpy(S.trams[i].destination, A[i][3]); for (int k = 0; k < 3; k++) S.trams[i].minutes[k] = M[i][k]; S.trams[i].maj = time(nullptr);
    }
    S.nbArrets = 4; }
  S.musique.connue = true; S.musique.joue = true; strcpy(S.musique.titre, "Lignes de nuit"); strcpy(S.musique.artiste, "Studio Nord");
  S.musique.duree = 214; S.musique.ecoule = 62; S.musique.recuA = horloge;
  S.chrono.cumul = 83400; S.chrono.nbTours = 2; S.chrono.tours[0] = 61200; S.chrono.tours[1] = 30100;

  char nom[256];
  const char *cadrans[] = {"signal", "binaire", "journee", "lissajous"};
  for (auto c : cadrans) {
    strcpy(S.r.cadran, c); S.ecran = E_CADRAN; contact();
    dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/cadran-%s.ppm", dossier, c); ecrire(nom);
  }
  strcpy(S.r.cadran, "signal");
  const char *noms[] = {"cadran", "notifications", "meteo", "tram", "agenda", "minuteur", "musique", "chrono", "reveil", "reglages"};
  for (int e = 1; e < NB_ECRANS; e++) {
    S.ecran = (Ecran)e; contact(); S.notifs[0].lu = S.notifs[1].lu = false;
    dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/%02d-%s.ppm", dossier, e + 1, noms[e]); ecrire(nom);
  }
  S.nbArrets = 1; S.ecran = E_TRAM; contact(); dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/04b-tram-un-arret.ppm", dossier); ecrire(nom);
  S.nbArrets = 4;
  S.ecran = E_REGLAGES; S.pageReglages = 2; S.wifiRelie = true; contact(); dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/10c-reglages-page3.ppm", dossier); ecrire(nom); S.pageReglages = 0;
  // accent violet, économie, toujours allumé, bannière, batterie faible
  strcpy(S.r.accent, "violet"); S.ecran = E_CADRAN; contact();
  dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/cadran-accent-violet.ppm", dossier); ecrire(nom);
  Notif n = notif("MSG", "msg", "Marc", "On se retrouve à 19 h devant le cinéma ?", 0);
  S.r.ndd = false; nouvelleNotif(n, false);
  dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/banniere.ppm", dossier); ecrire(nom);
  S.banniere = -1; S.notifImpulsion = 0; strcpy(S.r.accent, "aucun");
  S.batt = 14; contact(); dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/economie-batterie-faible.ppm", dossier); ecrire(nom);
  S.batt = 78; S.r.aod = true; S.poignetBaisse = true; dessinerEcran(millisMontre()); snprintf(nom, sizeof nom, "%s/toujours-allume.ppm", dossier); ecrire(nom);
  printf("aperçus écrits dans %s\n", dossier);
  return 0;
}
