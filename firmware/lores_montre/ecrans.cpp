// Écrans de la montre glitch. Coordonnées reprises telles quelles de la maquette
// (toile 410 × 502). Aucune lueur, aucun dégradé, aucune bande glitch : les écrans changent net.
#include "ecrans.h"
#include "dessin.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <ctype.h>
#ifdef LORES_HOTE   // aperçu sur l’ordinateur : pas de port série
#define JOURNAL(...) ((void)0)
#else
#define JOURNAL(...) Serial.printf(__VA_ARGS__)
#endif

#ifndef PI
#define PI 3.14159265358979f
#endif
#define W LCD_W
#define H LCD_H

Etat S;
static uint32_t tGele = 0;   // temps de l’animation, figé 4 s après le dernier geste

static const char *JOURS[] = {"DIM", "LUN", "MAR", "MER", "JEU", "VEN", "SAM"};
static const char *NOMS_ECRANS[] = {"CADRAN", "NOTIFS", "MÉTÉO", "TRAM", "AGENDA", "MINUTEUR", "MUSIQUE", "CHRONO", "RÉVEIL", "RÉGLAGES"};

// ---------- règles communes ----------
bool battFaible() { return S.batt <= 20; }
bool economie() { return !strcmp(S.r.eco, "oui") || (!strcmp(S.r.eco, "auto") && battFaible()); }
static bool dansPlage(int m, int de, int a) { return de <= a ? (m >= de && m < a) : (m >= de || m < a); }
static int minuteDuJour() { time_t q = time(nullptr); struct tm d; localtime_r(&q, &d); return d.tm_hour * 60 + d.tm_min; }
// Heures de nuit : écran au minimum, pas de toujours allumé ni de poignet levé, notifications en silence,
// Wi-Fi coupé et Bluetooth au ralenti. Le réveil sonne quand même.
bool nuitActive() { return S.heureValide && S.r.nuit && dansPlage(minuteDuJour(), S.r.nuitDe, S.r.nuitA); }
bool tramHeure() {
  if (!S.heureValide) return false;
  int m = minuteDuJour();
  for (int i = 0; i < 2; i++) if (S.r.tramH[i] && dansPlage(m, S.r.tramDe[i], S.r.tramA[i])) return true;
  return false;
}
bool aodEffectif() { return S.r.aod && !economie() && !nuitActive(); }
bool nddActif(const struct tm &t) {
  if (S.silence) return true;
  if (!S.r.ndd) return false;
  int m = t.tm_hour * 60 + t.tm_min, de = S.r.nddDe, a = S.r.nddA;
  return de <= a ? (m >= de && m < a) : (m >= de || m < a);
}
static const struct { const char *id, *nom; uint32_t c; } ACCENTS[] = {
  {"aucun", "AUCUN", 0}, {"violet", "VIOLET", 0x8570FF}, {"bleu", "BLEU", 0x4AA8FF},
  {"menthe", "MENTHE", 0x3FD9A0}, {"ambre", "AMBRE", 0xFFB23F}, {"rose", "ROSE", 0xFF6FB5}, {"perso", "PERSO", 0}};
uint16_t accent() {
  if (!strcmp(S.r.accent, "perso")) return rgb565(S.r.accentPerso);
  for (auto &a : ACCENTS) if (!strcmp(a.id, S.r.accent) && a.c) return rgb565(a.c);
  return BLANC;
}
const char *nomAccent() {
  static char hex[8];
  if (!strcmp(S.r.accent, "perso")) { snprintf(hex, sizeof hex, "#%06X", (unsigned)S.r.accentPerso); return hex; }
  for (auto &a : ACCENTS) if (!strcmp(a.id, S.r.accent)) return a.nom;
  return "AUCUN";
}
int nbNonLues() { int n = 0; for (int i = 0; i < S.nbNotifs; i++) if (!S.notifs[i].lu) n++; return n; }

static struct tm maintenant() { time_t t = time(nullptr); struct tm r; localtime_r(&t, &r); return r; }
static void hm(char *b, int h, int m) { snprintf(b, 6, "%02d:%02d", h % 100, m % 100); }
static void virgule(char *s) { for (; *s; s++) if (*s == '.') *s = ','; }

uint32_t delaiVeille() { return economie() || nuitActive() ? 5000 : (uint32_t)S.r.veille * 1000; }
bool enVeille(uint32_t t) { return S.poignetBaisse || t - S.dernierContact > delaiVeille(); }

// ---------- barre du haut et batterie ----------
// En-tête en 18 px : à 15 px, date et batterie étaient trop petites sur la vraie montre (essai du 21/12).
static const int T_ENTETE = 24, Y_ENTETE = 48, Y_LIGNE_ENTETE = 64;   // 24 px depuis le 2e essai (18 encore trop petit)
// Wi-Fi dans l’en-tête, à gauche de la batterie (demandé le 21/12) : blanc si relié, gris et barré sinon
static int wifi(int xd, int y) {
  // dessinée au pixel : point + deux arcs de 4 px d’épaisseur, en éventail à 45° (« pas encore satisfait », 21/12)
  const int LI = 28, HI = 21; int x = xd - LI, y0 = y - HI + 1; bool ok = S.wifiRelie;
  uint16_t c = ok ? BLANC : rgb565(0x5A5A5A);
  for (int py = 0; py < HI; py++) for (int px = 0; px < LI; px++) {
    float dx = px - (LI - 1) / 2.0f, dy = (HI - 1) - py, d = sqrtf(dx * dx + dy * dy);
    bool dansAngle = fabsf(dx) <= dy * 1.05f;
    if (d <= 3.2f || (dansAngle && ((d >= 8 && d <= 12) || (d >= 16 && d <= 20.5f)))) rect(x + px, y0 + py, 1, 1, c);
  }
  if (!ok) {   // barre blanche de 3 px, détourée de noir, du coin haut gauche au coin bas droit
    for (int k = 0; k <= 22; k++) { int bx = x + 2 + k, by = y0 - 1 + k; rect(bx - 2, by - 2, 7, 7, NOIR); }
    for (int k = 0; k <= 22; k++) { int bx = x + 2 + k, by = y0 - 1 + k; rect(bx, by, 3, 3, BLANC); }
  }
  return x;
}
static int batterie(int xd, int y) {   // renvoie le bord gauche de ce qui est dessiné
  char b[8]; snprintf(b, sizeof b, "%d%%", S.batt);   // sans espace (demandé le 21/12)
  uint16_t c = battFaible() ? ROUGE : BLANC;
  int tw = monoTxt(b, xd, y, T_ENTETE, c, DROITE);
  // 5 barres, une par tranche de 20 % (1–20 % = 1 barre … 81–100 % = 5), demandé le 21/12
  // jauge réduite de moitié (« elle prend beaucoup de place », 21/12) : 5 barres de 4 px, 28 px en tout
  int x0 = xd - tw - 8 - 28;
  int on = S.batt <= 0 ? 0 : (S.batt + 19) / 20;
  for (int i = 0; i < 5; i++) rect(x0 + i * 6, y - 16, 4, 16, i < on ? c : FONCE);
  if (S.charge) {   // en charge : un éclair dessiné en pixels (le « + » ne se comprenait pas)
    static const char *E[] = {"....##", "...##.", "..##..", ".#####", "...##.", "..##..", ".##...", "##...."};
    int xe = x0 - 8 - 12, ye = y - 16;
    for (int r = 0; r < 8; r++) for (int k = 0; k < 6; k++) if (E[r][k] == '#') rect(xe + k * 2, ye + r * 2, 2, 2, c);
    x0 = xe;
  }
  return wifi(x0 - 8, y);
}
// NUIT / NPD / ÉCO après le titre, seulement s’il reste la place avant la batterie
// Ne pas déranger et heures de nuit : un croissant de lune dessiné (à la place de « NPD » / « NUIT », 21/12)
static void lune(int x, int yBase, uint16_t c) {
  static const char *const I[] = {"...####.", ".###....", ".##.....", "##......", "##......", "##......", ".##.....", ".###...#", "...####."};
  for (int r = 0; r < 9; r++) for (int k = 0; I[r][k]; k++) if (I[r][k] == '#') rect(x + k * 2, yBase - 18 + r * 2, 2, 2, c);
}
static void drapeaux(int x, int xMax, bool nuit, bool npd, bool eco) {
  if (nuit || npd) { if (x + 16 > xMax - 4) return; lune(x, Y_ENTETE, BLANC); x += 16 + 12; }
  if (eco) {
    int w = largeur(mono(T_ENTETE), "ÉCO");
    if (x + w > xMax - 4) return;
    monoTxt("ÉCO", x, Y_ENTETE, T_ENTETE, battFaible() ? ROUGE : BLANC);
  }
}
static void barre(Ecran e) {
  int tw = monoTxt(NOMS_ECRANS[e], 36, Y_ENTETE, T_ENTETE, GRIS);   // sans numéro : en 24 px, « 02 / NOTIFICATIONS » touchait la batterie
  struct tm t = maintenant();
  int xb = batterie(374, Y_ENTETE);
  drapeaux(36 + tw + 10, xb, nuitActive(), nddActif(t), economie());
  ligneH(36, 374, Y_LIGNE_ENTETE);
}

// ---------- le signal : ce que l’onde raconte ----------
enum TypeSignal { CALME, NOTIF, PLUIE, FAIBLE };
static float pluieProchaine() { return S.meteo.valide ? fmaxf(S.meteo.pluie[0], S.meteo.pluie[1]) : 0; }
static TypeSignal signalType(uint32_t t) {
  if (battFaible()) return FAIBLE;
  if (t < S.notifImpulsion) return NOTIF;
  if (pluieProchaine() >= .1f) return PLUIE;
  return CALME;
}
static const char *signalNom(TypeSignal s) {
  return s == FAIBLE ? "BATTERIE FAIBLE" : s == NOTIF ? "NOTIFS" : s == PLUIE ? "PLUIE DANS L’HEURE" : "RIEN À SIGNALER";
}
struct Forme { TypeSignal type; float ph; float echelle; };
static float forme(float u, void *ctx) {
  Forme *f = (Forme *)ctx; u *= f->echelle;
  switch (f->type) {
    case CALME: return sinf(u * PI * 4 + f->ph) * .5f;
    case NOTIF: { float c = fmodf(f->ph * .08f, 1.4f) - .2f, d = (u - c) * 14; return expf(-d * d) * cosf(d * 9); }
    case PLUIE: {
      const float *p = S.meteo.pluie; float x = u * 11; int i = (int)x; if (i > 11) i = 11; float fr = x - i;
      float v = p[i] * (1 - fr) + p[i < 11 ? i + 1 : 11] * fr; return fminf(1, v / 2) * 2 - 1;
    }
    default: return 0;
  }
}
static uint16_t couleurOnde() { return battFaible() ? ROUGE : accent(); }

// ---------- cadrans ----------
static void barres24(const struct tm &d, int y, int tl = 18) {
  int hh = d.tm_hour;
  for (int i = 0; i < 24; i++) {
    int x = 36 + i * 14;
    if (i < hh) raye(x, y, 10, 22, BLANC, 3, 1);
    else if (i == hh) rect(x, y, 10, 22, accent());
    else rect(x, y + 21, 10, 1, FONCE);
  }
  const char *l[] = {"00", "06", "12", "18", "24"};
  for (int i = 0; i < 5; i++) monoTxt(l[i], 36 + i * 84 - (i == 4 ? (tl > 20 ? 30 : 22) : 0), y + (tl > 20 ? 48 : 44), tl, GRIS);
}
static void notifBloc(int xd, int y) {
  int n = nbNonLues();
  if (!S.r.iphone) { monoTxt("IPHONE", xd, y + 22, 18, GRIS, DROITE); monoTxt("COUPÉ", xd, y + 44, 18, GRIS, DROITE); return; }
  if (!S.iphoneRelie && !n) { monoTxt("IPHONE", xd, y + 22, 18, GRIS, DROITE); monoTxt("PAS RELIÉ", xd, y + 44, 18, GRIS, DROITE); return; }
  if (n) {
    char c[4]; snprintf(c, sizeof c, "%d", n > 9 ? 9 : n);
    int lc = monoTxt(c, xd, y + 44, 44, BLANC, DROITE);
    monoTxt(n == 1 ? "NOTIF." : "NOTIFS", xd - lc - 10, y + 22, 18, BLANC, DROITE);
    monoTxt("À LIRE", xd - lc - 10, y + 44, 18, GRIS, DROITE);
  } else { monoTxt("RIEN", xd, y + 22, 18, GRIS, DROITE); monoTxt("DE NEUF", xd, y + 44, 18, GRIS, DROITE); }
}
static const char *ciel(int code) {
  if (code == 0) return "Ciel clair"; if (code == 1) return "Peu nuageux"; if (code == 2) return "Nuageux"; if (code == 3) return "Couvert";
  if (code == 45 || code == 48) return "Brouillard"; if (code >= 51 && code <= 57) return "Bruine"; if (code >= 61 && code <= 67) return "Pluie";
  if (code >= 71 && code <= 77) return "Neige"; if (code >= 80 && code <= 82) return "Averses"; if (code >= 85 && code <= 86) return "Averses de neige";
  if (code >= 95) return "Orage"; return "-";
}
static void infos(int y, uint32_t ta, bool avecOnde = true) {
  TypeSignal s = signalType(millisMontre());
  int yy = y;
  if (avecOnde) {
    monoTxt(signalNom(s), 36, y + 22, 18, s == FAIBLE ? ROUGE : GRIS);
    Forme f{s, ta / 600.0f, 1}; onde(36, 374, y + 44, 9, forme, &f, couleurOnde());
    yy = y + 56;
  }
  if (S.r.meteoCadran) {
    if (S.meteo.valide) {
      char t[8]; snprintf(t, sizeof t, "%d", S.meteo.temp);
      int lt = monoTxt(t, 36, yy + 58, 44, BLANC);
      monoTxt("°", 36 + lt, yy + 42, 30, BLANC);              // collé au chiffre, calé sur son haut
      int xt = 36 + lt + 26;
      interTxt(ciel(S.meteo.code), xt, yy + 36, 22, BLANC);
      char l[40]; float p = pluieProchaine();
      if (p >= .1f) { snprintf(l, sizeof l, "PLUIE %.1f MM/H", p); virgule(l); }
      else snprintf(l, sizeof l, "MAX %d · MIN %d", S.meteo.tmax, S.meteo.tmin);
      monoTxt(l, xt, yy + 58, 18, GRIS);
    } else monoTxt("MÉTÉO…", 36, yy + 40, 18, GRIS);
  }
  if (S.r.notifCadran) notifBloc(374, yy + 14);
}
static int jourAnnee(const struct tm &d) { return d.tm_yday + 1; }
static int semaineISO(const struct tm &d) {
  int wd = (d.tm_wday + 6) % 7;                 // lundi = 0
  int w = (d.tm_yday - wd + 10) / 7;
  int an = d.tm_year + 1900;
  auto longue = [](int y) { int p = (y + y / 4 - y / 100 + y / 400) % 7, q = ((y - 1) + (y - 1) / 4 - (y - 1) / 100 + (y - 1) / 400) % 7; return p == 4 || q == 3; };
  if (w < 1) return longue(an - 1) ? 53 : 52;
  if (w == 53 && !longue(an)) return 1;
  return w;
}
static void cadranEco(const struct tm &d) {
  char b[48];
  snprintf(b, sizeof b, "%s %02d.%02d", JOURS[d.tm_wday], d.tm_mday, d.tm_mon + 1);
  int tw = monoTxt(b, 36, Y_ENTETE, T_ENTETE, BLANC);
  int xb = batterie(374, Y_ENTETE);
  drapeaux(36 + tw + 10, xb, false, false, true);
  ligneH(36, 374, Y_LIGNE_ENTETE);
  char h[6]; hm(h, d.tm_hour, d.tm_min); chiffres(h, (W - largeurChiffres(h, 20)) / 2, 140, 20, BLANC);
  ligneH(36, 374, 330);
  monoTxt("MODE ÉCO", 36, 366, 24, battFaible() ? ROUGE : GRIS_CLAIR);
  monoTxt(!strcmp(S.r.eco, "auto") ? "SOUS 20%" : "À LA MAIN", 374, 366, 24, GRIS_CLAIR, DROITE);
  if (S.meteo.valide) { snprintf(b, sizeof b, "%d°", S.meteo.temp); monoTxt(b, 36, 404, 24, BLANC); }
  int n = nbNonLues();
  if (!S.r.iphone) snprintf(b, sizeof b, "IPHONE COUPÉ");
  else if (n) snprintf(b, sizeof b, "%d NOTIF%s À LIRE", n, n > 1 ? "S" : "");
  else snprintf(b, sizeof b, "RIEN DE NEUF");
  monoTxt(b, 374, 404, 18, n ? BLANC : GRIS_CLAIR, DROITE);
}
static void heureBinaire(const struct tm &d, int y, bool actif) {
  int v[4] = {d.tm_hour / 10, d.tm_hour % 10, d.tm_min / 10, d.tm_min % 10}, bitsMax[4] = {2, 4, 3, 4};
  const int c = 32, pas = 38; int xs[4] = {86, 86 + pas, 86 + 2 * pas + 30, 86 + 3 * pas + 30};
  const char *p[] = {"8", "4", "2", "1"};
  for (int j = 0; j < 4; j++) monoTxt(p[j], 70, y + j * pas + 24, 18, GRIS_CLAIR, DROITE);
  for (int col = 0; col < 4; col++) {
    for (int j = 0; j < 4; j++) {
      int bit = 3 - j, x = xs[col], yy = y + j * pas;
      if (bit >= bitsMax[col]) continue;
      if ((v[col] >> bit) & 1) raye(x, yy, c, c, BLANC, 3, 2); else cadre(x, yy, c, c, FONCE);
    }
    char n[3]; snprintf(n, sizeof n, "%d", v[col]); monoTxt(n, xs[col] + c / 2, y + 4 * pas + 20, 24, BLANC, CENTRE);
  }
  rect(xs[1] + c + 13, y + pas + 12, 4, 4, GRIS); rect(xs[1] + c + 13, y + 2 * pas + 18, 4, 4, GRIS);
  if (!S.r.secondes) return;
  monoTxt("SEC", 374, y + 18, 18, GRIS_CLAIR, DROITE);
  for (int k = 0; k < 6; k++) {   // libellés en 18 px, pas de 24 px (21/12)
    int bit = 5 - k, yk = y + 34 + k * 24; bool on = (d.tm_sec >> bit) & 1;
    if (actif) { if (on) rect(322, yk, 14, 14, accent()); else rect(322, yk + 13, 14, 1, rgb565(0x4A4A4A)); }
    char n[4]; snprintf(n, sizeof n, "%d", 1 << bit); monoTxt(n, 374, yk + 15, 18, GRIS_CLAIR, DROITE);
  }
}
static void cadranJournee(const struct tm &d, uint32_t t, uint32_t ta, const char *h) {
  int min = d.tm_hour * 60 + d.tm_min, hh = d.tm_hour;
  monoTxt(h, 36, 108, 44, BLANC);
  char b[32];
  snprintf(b, sizeof b, "%d PASSÉES", min); monoTxt(b, 374, 86, 18, GRIS_CLAIR, DROITE);
  snprintf(b, sizeof b, "%d À VENIR", 1440 - min); monoTxt(b, 374, 110, 18, BLANC, DROITE);
  const int y0 = 132, dy = 8; const float dx = 338.0f / 60; bool actif = t < S.actifJusqua;
  for (int r = 0; r < 24; r++) {
    int y = y0 + r * dy; bool cour = r == hh;
    for (int c = 0; c < 60; c++) {
      int i = r * 60 + c, x = 36 + (int)lroundf(c * dx);
      if (i < min) rect(x, y + (cour ? 0 : 1), cour ? 4 : 2, cour ? 4 : 2, cour ? BLANC : rgb565(0x7A7A7A));
      else if (i == min) { if (!actif || (t / 500) % 2) rect(x - 1, y - 3, 5, 10, BLANC); }
      else if (c % 15 == 0) rect(x + 1, y + 1, 1, 1, rgb565(0x4A4A4A));
    }
    if ((r % 6 == 0 && abs(r - hh) > 2) || cour) { snprintf(b, sizeof b, "%02d", r); monoTxt(b, 32, y + 7, 18, cour ? BLANC : GRIS_CLAIR, DROITE); }
  }
}
static void cadranLissajous(const struct tm &d, uint32_t ta, const char *h) {
  int a = d.tm_hour % 12 ? d.tm_hour % 12 : 12, b = d.tm_min / 5 + 1;
  float dl = (d.tm_min % 5) * .3f + .2f; const float cx = W / 2.0f, cy = 172, r = 96;
  for (int k = 0; k < 1400; k++) {
    float th = k / 1400.0f * PI * 2;
    rect((int)lroundf(cx + r * sinf(a * th + dl) - 1), (int)lroundf(cy + r * .92f * sinf(b * th) - 1), 2, 2, BLANC);
  }
  monoTxt(h, 36, 316, 30, BLANC);
  char l[40]; snprintf(l, sizeof l, "A %d · B %d · Δ %.1f", a, b, dl); virgule(l);
  monoTxt(l, 374, 312, 18, GRIS_CLAIR, DROITE);
}
// coupe s (UTF-8) pour qu’il tienne dans lmax avec la police p
static void tronquer(const Police &p, char *s, int lmax) {   // coupe avec « … » si le texte est trop long
  if (largeur(p, s) <= lmax) return;
  size_t n = strlen(s);
  while (n > 0) {
    n--; while (n > 0 && ((uint8_t)s[n] & 0xC0) == 0x80) n--;
    while (n > 0 && s[n - 1] == ' ') n--;
    char t[100]; memcpy(t, s, n); strcpy(t + n, "…");
    if (largeur(p, t) <= lmax) { strcpy(s, t); return; }
  }
  s[0] = 0;
}
// lever et coucher du soleil, calculés sur la montre (choix de Laurent du 21/12, à la place du prochain rendez-vous)
static void heureSoleil(const struct tm &d, bool matin, char *b);
// petites icônes en pixels de 2 px, posées sur la ligne de base y (13 × 11 cases)
static void icone(const char *const *m, int lignes, int x, int y, uint16_t c) {
  int y0 = y - lignes * 2;
  for (int r = 0; r < lignes; r++) for (int k = 0; m[r][k]; k++) if (m[r][k] == '#') rect(x + k * 2, y0 + r * 2, 2, 2, c);
}
static const char *const LEVER_I[] = {".......#.......", "......###......", ".....#####.....", "....##.#.##....", ".......#.......", "...............",
                                      ".....#####.....", "...#########...", "..###########..", ".#############.", "...............", "###############"};
static const char *const COUCHER_I[] = {".......#.......", "....##.#.##....", ".....#####.....", "......###......", ".......#.......", "...............",
                                        ".....#####.....", "...#########...", "..###########..", ".#############.", "...............", "###############"};
static void ligneSoleil(const struct tm &d, int y) {
  // icônes à la place des mots (demandé le 21/12) : soleil qui monte à gauche, qui descend à droite
  char lv[12], cc[12];
  heureSoleil(d, true, lv); heureSoleil(d, false, cc);
  // groupe centré sous l’heure (21/12) : [lever] 08:42    [coucher] 16:39
  int lt = largeur(mono(24), lv), lc = largeur(mono(24), cc), ecart = 44;
  int x = (W - (30 + 10 + lt + ecart + 30 + 10 + lc)) / 2;
  icone(LEVER_I, 12, x, y, GRIS_CLAIR); x += 40; monoTxt(lv, x, y, 24, BLANC); x += lt + ecart;
  icone(COUCHER_I, 12, x, y, GRIS_CLAIR); x += 40; monoTxt(cc, x, y, 24, BLANC);
}
// iPhone en pixels : contour 14 × 22, barrette en bas ; barré quand la liaison est coupée
static void iconeIphone(int x, int yBase, uint16_t c, bool barre) {   // 18 × 30, barré en diagonale si absent
  cadre(x, yBase - 30, 18, 30, c); cadre(x + 1, yBase - 29, 16, 28, c); rect(x + 6, yBase - 6, 6, 2, c);
  if (barre) {   // barre épaisse détourée de noir, comme le Wi-Fi
    for (int k = 0; k <= 16; k++) rect(x - 5 + k * 2, yBase - 35 + k * 2, 7, 7, NOIR);
    for (int k = 0; k <= 16; k++) rect(x - 3 + k * 2, yBase - 33 + k * 2, 3, 3, BLANC);
  }
}
// bas du cadran Signal : température et ciel à gauche, notifications à droite, tout en 24 px et plus
static void basSignal(int y) {
  if (S.r.meteoCadran) {
    if (S.meteo.valide) {
      char t[8]; snprintf(t, sizeof t, "%d", S.meteo.temp);
      int lt = monoTxt(t, 36, y + 54, 44, BLANC);
      monoTxt("°", 36 + lt, y + 38, 30, BLANC);
      char c[24]; strncpy(c, ciel(S.meteo.code), sizeof c - 1); c[sizeof c - 1] = 0;
      tronquer(inter(22), c, 230 - (36 + lt + 26));
      interTxt(c, 36 + lt + 26, y + 34, 22, BLANC);
      char l[24]; snprintf(l, sizeof l, "%d / %d", S.meteo.tmin, S.meteo.tmax);
      monoTxt(l, 36 + lt + 26, y + 58, 24, GRIS);
    } else monoTxt("MÉTÉO…", 36, y + 40, 24, GRIS);
  }
  if (!S.r.notifCadran) return;
  // une seule ligne, avec une icône d’iPhone (« IPHONE ABSENT prend deux lignes », 21/12)
  int n = nbNonLues(); int yb = y + 54;
  // sans texte (« que veut dire RIEN ? », 21/12) : icône seule si relié, barrée si absent, + chiffre s’il y a du neuf
  bool absent = !S.r.iphone || !S.iphoneRelie;
  if (!n || !S.r.iphone) { iconeIphone(374 - 18, yb, absent ? GRIS : BLANC, absent); return; }
  char c[4]; snprintf(c, sizeof c, "%d", n > 9 ? 9 : n);
  int lc = monoTxt(c, 374, yb, 44, BLANC, DROITE);
  iconeIphone(374 - lc - (absent ? 20 : 12) - 18, yb, absent ? GRIS : BLANC, absent);
}
static void ligneCentre(const struct tm &d, uint32_t t, int y) {   // même ligne que Signal pour les autres cadrans (21/12)
  TypeSignal sg = signalType(t);
  if (sg != CALME) monoTxt(signalNom(sg), W / 2, y, 24, sg == FAIBLE ? ROUGE : BLANC, CENTRE);
  else ligneSoleil(d, y);
}
static void cadran(uint32_t t, uint32_t ta) {
  struct tm d = maintenant();
  if (economie()) { cadranEco(d); return; }
  char b[48];
  snprintf(b, sizeof b, "%s %02d.%02d", JOURS[d.tm_wday], d.tm_mday, d.tm_mon + 1);   // sans l’année : en 24 px elle touchait la batterie
  int tw = monoTxt(b, 36, Y_ENTETE, T_ENTETE, BLANC);
  int xb = batterie(374, Y_ENTETE);
  drapeaux(36 + tw + 10, xb, nuitActive(), nddActif(d), false);
  ligneH(36, 374, Y_LIGNE_ENTETE);
  char h[6]; hm(h, d.tm_hour, d.tm_min);
  // autres cadrans : même bas que Signal (ligne du soleil centrée, météo et iPhone en 24 px)
  bool autre = true;
  if (!strcmp(S.r.cadran, "binaire")) { heureBinaire(d, 78, t < S.actifJusqua); barres24(d, 270, 24); }
  else if (!strcmp(S.r.cadran, "journee")) cadranJournee(d, t, ta, h);
  else if (!strcmp(S.r.cadran, "lissajous")) cadranLissajous(d, ta, h);
  else autre = false;
  if (autre) { ligneCentre(d, t, 364); ligneH(36, 374, 398); basSignal(406); return; }
  // Signal : tout le texte en 24 px au moins, gris éclairci, rien dans les 50 px du bas près des bords
  // (« textes vraiment trop petits, pas assez contrastés, écran incurvé en bas », essai du 21/12)
  chiffres(h, (W - largeurChiffres(h, 20)) / 2, 100, 20, BLANC);   // descendue : l’heure et la ligne du soleil forment un bloc (21/12)
  TypeSignal sg = signalType(t);
  if (sg != CALME) monoTxt(signalNom(sg), W / 2, 226, 24, sg == FAIBLE ? ROUGE : BLANC, CENTRE);
  else ligneSoleil(d, 226);
  Forme f{sg, ta / 600.0f, 1};
  if (S.r.secondes) {   // trotteuse tant que l’écran est allumé : fluide 4 s après un geste, puis d’un cran par seconde
    // fraction de seconde mesurée depuis le dernier changement de tm_sec : avec t % 1000, les deux horloges
    // n’étant pas calées, la trotteuse reculait puis sautait (« saccadé bizarre », essai du 21/12)
    static int secPrec = -1; static uint32_t tSec = 0;
    if (d.tm_sec != secPrec) { secPrec = d.tm_sec; tSec = t; }
    float fr = t < S.actifJusqua ? fminf(.999f, (t - tSec) / 1000.0f) : 0;
    float sec = d.tm_sec + fr; int xc = 36 + (int)lroundf(sec / 60 * 338);
    for (int x = 36; x <= 374; x += 6) rect(x, 298, 2, 1, rgb565(0x333333));
    f.echelle = (xc - 36) / 338.0f;
    if (xc > 38) onde(36, xc, 298, 16, forme, &f, couleurOnde());
    rect(xc, 274, 1, 48, accent());
    snprintf(b, sizeof b, "%02d", (int)sec);
    if (xc > 330) monoTxt(b, xc - 6, 290, 24, accent(), DROITE); else monoTxt(b, xc + 6, 290, 24, accent());
  } else onde(36, 374, 298, 16, forme, &f, couleurOnde());
  barres24(d, 332, 24); ligneH(36, 374, 398);   // descendu : il restait de la place en bas (21/12)
  basSignal(406);
}
static void cadranRepos() {
  // toujours allumé : gris plus clair qu’avant (9A → C8, 7A → A0, 21/12), léger décalage chaque minute contre le marquage
  struct tm d = maintenant();
  int dx = (d.tm_min % 5 - 2) * 3, dy = (d.tm_min % 3 - 1) * 3;
  char h[6]; hm(h, d.tm_hour, d.tm_min);
  chiffres(h, (W - largeurChiffres(h, 20)) / 2 + dx, 170 + dy, 20, rgb565(0xC8C8C8));
  // date « LUN.21.12 » et batterie en 24 px (demandé le 21/12) ; température retirée faute de place
  char b[24];
  snprintf(b, sizeof b, "%s.%02d.%02d", JOURS[d.tm_wday], d.tm_mday, d.tm_mon + 1); monoTxt(b, 50 + dx, 324 + dy, 24, rgb565(0xB4B4B4)); monoTxt(b, 51 + dx, 324 + dy, 24, rgb565(0xB4B4B4));   // doublé d’1 px : plus gras (21/12)
  snprintf(b, sizeof b, "%d%%", S.batt); { uint16_t cb = battFaible() ? rgb565(0xA33B34) : rgb565(0xB4B4B4); monoTxt(b, 359 + dx, 324 + dy, 24, cb, DROITE); monoTxt(b, 360 + dx, 324 + dy, 24, cb, DROITE); }
  if (nbNonLues()) rect(W / 2 - 4 + dx, 348 + dy, 8, 8, rgb565(0x8A8A8A));
}

// ---------- écrans secondaires ----------
static void heureDe(time_t q, char *b) { struct tm t; localtime_r(&q, &t); hm(b, t.tm_hour, t.tm_min); }
static void ecranNotifs() {
  barre(E_NOTIFS);
  if (!S.r.iphone) { monoTxt("IPHONE COUPÉ", 36, 100, 14, GRIS); monoTxt("À RÉACTIVER DANS RÉGLAGES", 36, 124, 12, GRIS); return; }
  if (!S.nbNotifs) { monoTxt(S.iphoneRelie ? "RIEN DE NEUF" : "IPHONE PAS RELIÉ", 36, 100, 14, GRIS); return; }
  int y = 64;
  for (int i = 0; i < S.nbNotifs && i < 4; i++) {
    const Notif &n = S.notifs[i];
    char ls[2][96]; int nl = couper(inter(17), n.texte, 330, ls, 2);
    int hc = 70 + nl * 22; if (y + hc > 500) break;
    if (n.lu) cadre(36, y + 18, 8, 8, GRIS); else rect(36, y + 18, 8, 8, BLANC);
    monoTxt(n.app, 54, y + 27, 12, GRIS);
    char h[6]; heureDe(n.quand, h); monoTxt(h, 374, y + 27, 12, GRIS, DROITE);
    interTxt(n.titre, 36, y + 54, 22, n.lu ? rgb565(0xBDBDBD) : BLANC);
    for (int k = 0; k < nl; k++) interTxt(ls[k], 36, y + 78 + k * 22, 17, GRIS_CLAIR);
    y += hc; ligneH(36, 374, y);
  }
}
static const char *dirVent(int deg) { static const char *D[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"}; return D[((deg % 360 + 360) % 360 + 22) / 45 % 8]; }
// lever et coucher du soleil (NOAA simplifié, comme la maquette), en minutes UTC
static bool soleil(const struct tm &d, float lat, float lon, float zenith, bool matin, int &minUTC) {
  float g = 2 * PI / 365 * d.tm_yday, rad = PI / 180;
  float eq = 229.18f * (0.000075f + 0.001868f * cosf(g) - 0.032077f * sinf(g) - 0.014615f * cosf(2 * g) - 0.040849f * sinf(2 * g));
  float dec = 0.006918f - 0.399912f * cosf(g) + 0.070257f * sinf(g) - 0.006758f * cosf(2 * g) + 0.000907f * sinf(2 * g) - 0.002697f * cosf(3 * g) + 0.00148f * sinf(3 * g);
  float c = cosf(zenith * rad) / (cosf(lat * rad) * cosf(dec)) - tanf(lat * rad) * tanf(dec);
  if (c < -1 || c > 1) return false;
  float ha = acosf(c) / rad; minUTC = (int)lroundf(720 - 4 * (lon + (matin ? ha : -ha)) - eq);
  return true;
}
bool faitJour() {
  if (!S.heureValide) return true;
  time_t q = time(nullptr); struct tm d; gmtime_r(&q, &d);
  int lev, cou; if (!soleil(d, LAT_DEFAUT, LON_DEFAUT, 90.833f, true, lev) || !soleil(d, LAT_DEFAUT, LON_DEFAUT, 90.833f, false, cou)) return true;
  int m = d.tm_hour * 60 + d.tm_min; return m >= lev && m < cou;
}
static long joursDepuis1970(int y, int m, int d) {  // calendrier civil → jours (H. Hinnant)
  y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}
static void heureSoleil(const struct tm &d, bool matin, char *b) {
  int m; if (!soleil(d, LAT_DEFAUT, LON_DEFAUT, 90.833f, matin, m)) { strcpy(b, "-"); return; }
  time_t instant = (time_t)joursDepuis1970(d.tm_year + 1900, d.tm_mon + 1, d.tm_mday) * 86400 + m * 60;
  heureDe(instant, b);
}
static void ecranMeteo() {
  barre(E_METEO);
  const Meteo &m = S.meteo;
  if (!m.valide) { monoTxt(!S.r.wifi ? "WI-FI COUPÉ" : nuitActive() ? "MODE NUIT" : !S.wifiRelie ? "WI-FI NON CONNECTÉ" : m.erreur ? "ÉCHEC MÉTÉO · TOUCHER POUR RÉESSAYER" : "CHARGEMENT…", 36, 100, 14, GRIS); return; }
  char b[48];
  snprintf(b, sizeof b, "%s · %s", m.ville, m.exemple ? "DONNÉES D’EXEMPLE" : "OPEN-METEO");
  monoTxt(b, 36, 80, 12, m.exemple ? BLANC : GRIS);
  snprintf(b, sizeof b, "%d", m.temp); chiffres(b, 36, 100, 16, BLANC);
  int xt = 36 + largeurChiffres(b, 16) + 12; monoTxt("°C", xt - 4, 122, 30, BLANC);
  interTxt(ciel(m.code), 200, 122, 22, BLANC);
  snprintf(b, sizeof b, "ressenti %d °C", m.ressenti); interTxt(b, 200, 148, 17, GRIS_CLAIR);
  snprintf(b, sizeof b, "max %d · min %d", m.tmax, m.tmin); interTxt(b, 200, 172, 17, GRIS_CLAIR);
  int tmin = 99, tmaxv = -99, iTmin = 0, iTmax = 0;
  for (int i = 0; i < 12; i++) { if (m.tempH[i] < tmin) { tmin = m.tempH[i]; iTmin = i; } if (m.tempH[i] > tmaxv) { tmaxv = m.tempH[i]; iTmax = i; } }
  float etendue = tmaxv > tmin ? tmaxv - tmin : 1;
  for (int i = 0; i < 12; i++) {
    int x = 36 + i * 28 + 8; float y = 232 - (m.tempH[i] - tmin) / etendue * 28;
    rect(x, (int)y, 4, 4, BLANC);
    if (i) { float py = 232 - (m.tempH[i - 1] - tmin) / etendue * 28; for (int k = 1; k < 7; k++) rect(x - 28 + k * 4, (int)(py + (y - py) * k / 7 + 1), 2, 2, FONCE); }
    if (i == iTmax) { snprintf(b, sizeof b, "%d°", m.tempH[i]); monoTxt(b, x + 2, (int)y - 8, 13, BLANC, CENTRE); }
    else if (i == iTmin) { snprintf(b, sizeof b, "%d°", m.tempH[i]); monoTxt(b, x + 2, (int)y + 20, 13, GRIS, CENTRE); }
  }
  float pmax = 2; int iP = 0;
  for (int i = 0; i < 12; i++) { if (m.pluie[i] > pmax) pmax = m.pluie[i]; if (m.pluie[i] > m.pluie[iP]) iP = i; }
  for (int i = 0; i < 12; i++) {
    int x = 36 + i * 28, h = (int)lroundf(m.pluie[i] / pmax * 70);
    if (h) raye(x, 320 - h, 18, h, BLANC, 3, 2);
    rect(x, 321, 18, 1, FONCE);
    if (i == iP && m.pluie[i] >= .1f) { snprintf(b, sizeof b, "%.1f mm", m.pluie[i]); virgule(b); monoTxt(b, x + 9 < 350 ? x + 9 : 350, 312 - h, 13, BLANC, CENTRE); }
  }
  struct tm d = maintenant();
  for (int k = 0; k <= 9; k += 3) { snprintf(b, sizeof b, "%02dH", (d.tm_hour + k) % 24); monoTxt(b, 36 + k * 28, 340, 12, GRIS); }
  char pl[32];
  if (m.pluie[iP] < .1f) strcpy(pl, "AUCUNE"); else { snprintf(pl, sizeof pl, "%02d H · %.1f MM", (d.tm_hour + iP) % 24, m.pluie[iP]); virgule(pl); }
  char lev[6], cou[6], sol[16]; heureSoleil(d, true, lev); heureSoleil(d, false, cou); snprintf(sol, sizeof sol, "%s / %s", lev, cou);
  char vent[24]; snprintf(vent, sizeof vent, "%d KM/H %s", m.vent, dirVent(m.dirVent));
  char maj[24]; long age = (long)(time(nullptr) - m.maj) / 60;
  if (!S.r.wifi) strcpy(maj, "WI-FI COUPÉ"); else if (m.exemple) strcpy(maj, "PAS ENCORE");
  else if (age < 1) strcpy(maj, "À L’INSTANT"); else snprintf(maj, sizeof maj, "IL Y A %ld MIN", age);
  const char *rows[4][2] = {{"VENT", vent}, {"PLUIE MAX", pl}, {"SOLEIL", sol}, {"MISE À JOUR", maj}};
  for (int i = 0; i < 4; i++) { int y = 376 + i * 30; ligneH(36, 374, y - 20); monoTxt(rows[i][0], 36, y, 12, GRIS); monoTxt(rows[i][1], 374, y, 14, BLANC, DROITE); }
}
// prochains passages encore à venir (minutes), corrigés du temps écoulé depuis la dernière réponse STIB
static int passages(const Tram &T, int p[3]) {
  int ecoule = (int)((time(nullptr) - T.maj) / 60), n = 0;
  for (int i = 0; i < 3; i++) if (T.minutes[i] >= 0 && T.minutes[i] - ecoule >= 0) p[n++] = T.minutes[i] - ecoule;
  return n;
}
static void ecranTramSeul(const ArretTram &A, const Tram &T) {   // un seul arrêt : grand format
  char b[64];
  monoTxt(A.arret, 36, 92, 15, BLANC);
  if (!T.valide) { monoTxt(T.etat, 36, 140, 15, GRIS); return; }
  int ecoule = (int)((time(nullptr) - T.maj) / 60);
  int y = 124; ligneH(36, 374, y);
  cadre(36, y + 18, 56, 40, BLANC); monoTxt(A.ligne, 64, y + 45, 20, BLANC, CENTRE);
  snprintf(b, sizeof b, "VERS %s", T.destination[0] ? T.destination : A.sens); monoTxt(b, 106, y + 44, 15, BLANC);
  int p[3], np = passages(T, p);
  if (!np) { monoTxt("PLUS DE PASSAGE PRÉVU", 36, y + 110, 15, GRIS); return; }
  snprintf(b, sizeof b, "%d", p[0]); chiffres(b, 36, y + 76, 12, BLANC);
  monoTxt(p[0] <= 1 ? "À QUAI" : "MIN", 36 + largeurChiffres(b, 12) + 12, y + 136, 15, BLANC);
  b[0] = 0; for (int i = 1; i < np; i++) { char m[12]; snprintf(m, sizeof m, "%s%d MIN", i > 1 ? " · " : "", p[i]); strncat(b, m, sizeof b - strlen(b) - 1); }
  monoTxt(np > 1 ? b : "-", 374, y + 136, 15, GRIS, DROITE);
  // « Pars maintenant » : le premier tram qu’on peut encore attraper à pied
  ligneH(36, 374, y + 170);
  int cible = -1; for (int i = 0; i < np; i++) if (p[i] >= A.marche) { cible = p[i]; break; }
  if (cible < 0) monoTxt("TROP TARD POUR CES PASSAGES", 36, y + 210, 15, GRIS);
  else if (cible - A.marche <= 1) monoTxt("PARS MAINTENANT", 36, y + 210, 22, accent());
  else { snprintf(b, sizeof b, "PARS DANS %d MIN", cible - A.marche); monoTxt(b, 36, y + 210, 22, BLANC); }
  snprintf(b, sizeof b, "%d MIN DE MARCHE", A.marche); monoTxt(b, 36, y + 238, 15, GRIS);
}
static void ecranTramListe() {   // plusieurs arrêts : une ligne chacun
  char b[64];
  const int h = 92, y0 = 64;
  for (int i = 0; i < S.nbArrets; i++) {
    const ArretTram &A = S.arrets[i]; const Tram &T = S.trams[i];
    int y = y0 + i * h;
    if (i) ligneH(36, 374, y);
    cadre(36, y + 14, 56, 40, BLANC); monoTxt(A.ligne, 64, y + 41, 20, BLANC, CENTRE);
    // nom de l’arrêt et sens, coupés pour laisser la place aux minutes
    char l[1][96];
    couper(mono(15), A.arret, 170, l, 1); monoTxt(l[0], 106, y + 30, 15, BLANC);
    snprintf(b, sizeof b, "VERS %s", T.destination[0] ? T.destination : A.sens);
    couper(mono(15), b, 170, l, 1); monoTxt(l[0], 106, y + 52, 15, GRIS);
    int p[3], np = T.valide ? passages(T, p) : 0;
    if (!T.valide || !np) {
      couper(mono(15), T.valide ? "PLUS DE PASSAGE" : T.etat, 268, l, 1); monoTxt(l[0], 106, y + 78, 15, GRIS);
      continue;
    }
    // prochain passage, en grand à droite
    if (p[0] <= 1) monoTxt("À QUAI", 374, y + 46, 22, BLANC, DROITE);
    else { snprintf(b, sizeof b, "%d", p[0]); int w = monoTxt("MIN", 374, y + 46, 15, BLANC, DROITE); monoTxt(b, 374 - w - 8, y + 46, 44, BLANC, DROITE); }
    // départ conseillé et passages suivants
    int cible = -1; for (int k = 0; k < np; k++) if (p[k] >= A.marche) { cible = p[k]; break; }
    if (cible < 0) monoTxt("TROP TARD", 106, y + 78, 15, GRIS);
    else if (cible - A.marche <= 1) monoTxt("PARS MAINTENANT", 106, y + 78, 15, accent());
    else { snprintf(b, sizeof b, "PARS DANS %d MIN", cible - A.marche); monoTxt(b, 106, y + 78, 15, BLANC); }
    b[0] = 0; for (int k = 1; k < np; k++) { char m[8]; snprintf(m, sizeof m, "%s%d", k > 1 ? " · " : "", p[k]); strncat(b, m, sizeof b - strlen(b) - 1); }
    if (np > 1) monoTxt(b, 374, y + 78, 15, GRIS, DROITE);
  }
}
static void ecranTram() {
  barre(E_TRAM);
  if (!S.nbArrets) {
    monoTxt("AUCUN ARRÊT RÉGLÉ", 36, 100, 15, GRIS);
    monoTxt("AJOUTE TES ARRÊTS DANS L’APPLI,", 36, 140, 15, GRIS);
    monoTxt("RUBRIQUE TRAM.", 36, 162, 15, GRIS);
    return;
  }
  const char *pause = !S.r.wifi ? "WI-FI COUPÉ" : nuitActive() ? "MODE NUIT" :
    economie() ? "MODE ÉCONOMIE" : !S.wifiRelie ? "WI-FI NON CONNECTÉ" :
    !S.heureValide ? "HEURE À SYNCHRONISER" : nullptr;
  if (pause) { monoTxt(pause, 36, 100, 15, GRIS); return; }
  if (!tramHeure() && !S.tramManuel) monoTxt("TOUCHER POUR VOIR LES PASSAGES", 36, 140, 13, GRIS);
  else if (S.nbArrets == 1) ecranTramSeul(S.arrets[0], S.trams[0]); else ecranTramListe();
  time_t maj = 0; for (int i = 0; i < S.nbArrets; i++) if (S.trams[i].maj > maj) maj = S.trams[i].maj;
  char b[64];
  if (!tramHeure() && !S.tramManuel) {
    char p[48] = "", h[12];
    for (int i = 0; i < 2; i++) if (S.r.tramH[i]) { snprintf(h, sizeof h, "%s%dH%02d", p[0] ? " · " : "", S.r.tramDe[i] / 60, S.r.tramDe[i] % 60); strncat(p, h, sizeof p - strlen(p) - 1); }
    snprintf(b, sizeof b, "HORS HEURES TRAM%s%s", p[0] ? " · " : "", p);
  } else if (maj) snprintf(b, sizeof b, "STIB · IL Y A %d MIN", (int)((time(nullptr) - maj) / 60)); else strcpy(b, "STIB");
  monoTxt(b, W / 2, 462, 18, GRIS, CENTRE);   // centré et remonté : les coins du bas sont arrondis
}
static void ecranAgendaAlertes() {   // sans lien iCal : les alertes du Calendrier de l’iPhone
  if (!S.nbAgenda) {
    monoTxt("AUCUN AGENDA RELIÉ", 36, 110, 24, BLANC);
    monoTxt("AJOUTE TES LIENS ICAL", 36, 150, 18, GRIS);
    monoTxt("DANS L’APPLI, RUBRIQUE", 36, 176, 18, GRIS);
    monoTxt("AGENDA.", 36, 202, 18, GRIS);
    return;
  }
  const Notif &n = S.agenda[0];
  monoTxt("DERNIÈRE ALERTE", 36, 98, 18, GRIS);
  char h[6]; heureDe(n.quand, h); monoTxt(h, 374, 98, 18, BLANC, DROITE);
  char ls[3][96]; int nl = couper(inter(34), n.titre, 338, ls, 2);
  for (int k = 0; k < nl; k++) interTxt(ls[k], 36, 140 + k * 40, 34, BLANC);
  nl = couper(inter(22), n.texte, 338, ls, 3);
  for (int k = 0; k < nl; k++) interTxt(ls[k], 36, 230 + k * 28, 22, GRIS_CLAIR);
  monoTxt("ALERTES DE L’IPHONE", W / 2, 462, 18, GRIS, CENTRE);
}
static void ecranAgenda() {
  barre(E_AGENDA);
  if (!S.nbRdv) {
    if (S.agendaRelie) { monoTxt("RIEN AUJOURD’HUI", 36, 110, 24, GRIS); return; }
    ecranAgendaAlertes(); return;
  }
  time_t now = time(nullptr); struct tm tn; localtime_r(&now, &tn);
  // ligne de temps 8 h – 22 h, comme la maquette
  const int x0 = 36, x1 = 374, h0 = 8, h1 = 22;
  auto X = [&](time_t q) { struct tm t; localtime_r(&q, &t); float v = (t.tm_hour + t.tm_min / 60.0f - h0) / (h1 - h0); if (v < 0) v = 0; if (v > 1) v = 1; return (int)(x0 + (x1 - x0) * v); };
  char b[64];
  for (int h = h0; h <= h1; h++) {
    int x = x0 + (x1 - x0) * (h - h0) / (h1 - h0); rect(x, 96, 1, h % 2 ? 4 : 8, h % 2 ? FONCE : GRIS);
    if (h % 4 == 0) { snprintf(b, sizeof b, "%02d", h); monoTxt(b, x + (h == h0 ? 10 : 0), 130, 18, GRIS, CENTRE); }
  }
  ligneH(x0, x1, 104, FONCE); rect(x0, 103, X(now) - x0, 3, BLANC);
  int suiv = -1; for (int i = 0; i < S.nbRdv; i++) if (!S.rdv[i].journee && S.rdv[i].debut > now) { suiv = i; break; }
  for (int i = 0; i < S.nbRdv; i++) {
    const RendezVous &r = S.rdv[i]; if (r.journee) continue; int x = X(r.debut);
    if (i == suiv) rect(x - 4, 84, 8, 8, accent()); else if (r.debut < now) rect(x - 2, 88, 4, 4, rgb565(0x6A6A6A)); else cadre(x - 4, 84, 8, 8, BLANC);
  }
  rect(X(now), 78, 1, 30, BLANC);
  if (suiv >= 0) {
    const RendezVous &r = S.rdv[suiv]; int dm = (int)((r.debut - now + 59) / 60);
    if (dm < 60) snprintf(b, sizeof b, "DANS %d MIN", dm); else snprintf(b, sizeof b, "DANS %d H %02d", dm / 60, dm % 60);
    // tout en 18 px et plus (« agenda encore peu lisible », 21/12) ; le nom de l’agenda sort de la liste
    monoTxt(b, 36, 166, 18, BLANC);
    char h[6]; heureDe(r.debut, h); chiffres(h, 36, 180, 10, BLANC);
    char ls[2][96]; couper(inter(34), r.titre, 338, ls, 1); interTxt(ls[0], 36, 272, 34, BLANC);
    snprintf(b, sizeof b, "%s", r.lieu[0] ? r.lieu : r.agenda); tronquer(inter(22), b, 338);
    interTxt(b, 36, 302, 22, GRIS_CLAIR);
  } else monoTxt("PLUS RIEN AUJOURD’HUI", 36, 180, 24, GRIS);
  int y = 320; ligneH(36, 374, y);
  for (int i = 0; i < S.nbRdv && y + 36 <= 440; i++) {
    const RendezVous &r = S.rdv[i]; if (i == suiv) continue;   // le prochain est déjà en grand au-dessus
    bool passe = !r.journee && r.debut < now; y += 36;
    char h[6]; if (r.journee) strcpy(h, "JOUR"); else heureDe(r.debut, h);
    int lh = monoTxt(h, 36, y, 24, passe ? GRIS : BLANC);
    char t2[48]; strncpy(t2, r.titre, sizeof t2 - 1); t2[sizeof t2 - 1] = 0; tronquer(inter(22), t2, 374 - (36 + lh + 14));
    interTxt(t2, 36 + lh + 14, y, 22, passe ? GRIS : BLANC);
  }
  long age = (long)(now - S.agendaMaj) / 60;
  if (age < 1) strcpy(b, "AGENDAS · À L’INSTANT"); else snprintf(b, sizeof b, "AGENDAS · IL Y A %ld MIN", age);
  monoTxt(b, W / 2, 474, 18, GRIS, CENTRE);   // sous la liste, centré : les coins du bas sont arrondis
}
static uint32_t resteMinuteur() {
  const Minuteur &M = S.minuteur;
  if (!M.marche) return M.reste;
  int32_t r = (int32_t)(M.finMs - millisMontre()); return r > 0 ? (r + 999) / 1000 : 0;
}
static void ecranMinuteur() {
  barre(E_MINUTEUR);
  const Minuteur &M = S.minuteur; uint32_t r = resteMinuteur(); char b[32];
  snprintf(b, sizeof b, "DURÉE %lu MIN", (unsigned long)(M.duree / 60)); monoTxt(b, 36, 92, 13, BLANC);
  monoTxt(M.marche ? "EN COURS" : r < M.duree ? "EN PAUSE" : "À L’ARRÊT", 374, 92, 13, M.marche ? BLANC : GRIS, DROITE);
  snprintf(b, sizeof b, "%02lu:%02lu", (unsigned long)(r / 60), (unsigned long)(r % 60));
  chiffres(b, (W - largeurChiffres(b, 18)) / 2, 130, 18, BLANC);
  int w = (int)(338 * r / (M.duree ? M.duree : 1)); rect(36, 268, w, 10, accent()); rect(36 + w, 277, 338 - w, 1, FONCE);
  ligneH(36, 374, 330);
  uint16_t off = M.marche ? GRIS : BLANC;
  cadre(36, 344, 104, 92, GRIS); monoTxt("− 1 MIN", 88, 396, 15, off, CENTRE);
  cadre(146, 344, 118, 92, BLANC); monoTxt(M.marche ? "ARRÊT" : (r < M.duree && r > 0) ? "REPRENDRE" : "DÉPART", 205, 396, 15, BLANC, CENTRE);
  cadre(270, 344, 104, 92, GRIS); monoTxt("+ 1 MIN", 322, 396, 15, off, CENTRE);
  monoTxt(S.r.sons && S.r.vib ? "BIP ET VIBREUR À LA FIN" : S.r.sons ? "BIP À LA FIN" : S.r.vib ? "VIBREUR À LA FIN" : "SONS COUPÉS", W / 2, 462, 18, GRIS, CENTRE);
}
static float posMusique() {
  const Musique &M = S.musique;
  float p = M.ecoule + (M.joue ? (millisMontre() - M.recuA) / 1000.0f : 0);
  return M.duree > 0 && p > M.duree ? M.duree : p;
}
static void mmss(float s, char *b) { int x = s < 0 ? 0 : (int)s; snprintf(b, 12, "%d:%02d", x / 60, x % 60); }
static void ecranMusique() {
  barre(E_MUSIQUE);
  if (!S.r.iphone) { monoTxt("IPHONE COUPÉ", 36, 100, 15, GRIS); return; }
  const Musique &M = S.musique;
  if (!M.connue) { monoTxt(S.iphoneRelie ? "RIEN EN LECTURE" : "IPHONE PAS RELIÉ", 36, 100, 15, GRIS); }
  else {
    monoTxt(M.joue ? "EN LECTURE" : "EN PAUSE", 36, 92, 13, M.joue ? BLANC : GRIS);
    char ls[2][96]; int nl = couper(inter(34), M.titre, 338, ls, 2);
    for (int k = 0; k < nl; k++) interTxt(ls[k], 36, 146 + k * 40, 34, BLANC);
    interTxt(M.artiste, 36, 196 + (nl > 1 ? 40 : 0), 20, GRIS_PALE);
    float p = posMusique(); int w = M.duree > 0 ? (int)(338 * p / M.duree) : 0;
    raye(36, 250, w, 12, accent(), 3, 1); rect(36 + w, 261, 338 - w, 1, FONCE);
    char a[12], d[12]; mmss(p, a); mmss(M.duree, d); monoTxt(a, 36, 286, 13, GRIS); monoTxt(d, 374, 286, 13, GRIS, DROITE);
  }
  cadre(36, 326, 104, 100, GRIS); triangle(98, 356, 40, BLANC, -1); rect(64, 356, 6, 40, BLANC);
  cadre(146, 326, 118, 100, BLANC);
  if (M.joue) { rect(188, 356, 12, 40, BLANC); rect(210, 356, 12, 40, BLANC); } else triangle(192, 356, 40, BLANC, 1);
  cadre(270, 326, 104, 100, GRIS); triangle(302, 356, 40, BLANC, 1); rect(332, 356, 6, 40, BLANC);
  monoTxt("APPLI EN COURS SUR L’IPHONE", W / 2, 462, 18, GRIS, CENTRE);
}
static uint32_t tempsChrono() { const Chrono &C = S.chrono; return C.cumul + (C.marche ? millisMontre() - C.debutMs : 0); }
static void fmtChrono(uint32_t ms, bool dix, char *b) {
  uint32_t s = ms / 1000;
  if (dix) snprintf(b, 16, "%02lu:%02lu,%lu", (unsigned long)(s / 60), (unsigned long)(s % 60), (unsigned long)(ms % 1000 / 100));
  else snprintf(b, 16, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}
static void ecranChrono(uint32_t t) {
  barre(E_CHRONO);
  const Chrono &C = S.chrono; uint32_t ms = tempsChrono(); bool actif = t < S.actifJusqua; char b[16];
  monoTxt(C.marche ? "EN COURS" : ms ? "À L’ARRÊT" : "PRÊT", 36, 92, 13, C.marche ? BLANC : GRIS);
  fmtChrono(ms, false, b); int lw = largeurChiffres(b, 16);
  chiffres(b, (W - lw) / 2 - (actif ? 14 : 0), 116, 16, BLANC);
  if (actif) { char d[4]; snprintf(d, sizeof d, ",%lu", (unsigned long)(ms % 1000 / 100)); monoTxt(d, (W + lw) / 2 - 6, 194, 30, BLANC); }
  for (int k = 0; k < C.nbTours && k < 3; k++) {
    int y = 232 + k * 28; char l[12]; snprintf(l, sizeof l, "TOUR %d", C.nbTours - k);
    monoTxt(l, 36, y, 13, GRIS); fmtChrono(C.tours[k], true, b); monoTxt(b, 374, y, 15, BLANC, DROITE);
  }
  ligneH(36, 374, 322);
  cadre(36, 340, 160, 96, GRIS); monoTxt(C.marche ? "TOUR" : "REMISE À 0", 116, 394, 15, (C.marche || ms) ? BLANC : GRIS, CENTRE);
  cadre(214, 340, 160, 96, BLANC); monoTxt(C.marche ? "ARRÊT" : "DÉPART", 294, 394, 18, BLANC, CENTRE);
}
static void ecranReveil() {
  barre(E_REVEIL);
  const Reglages &r = S.r; char h[6]; hm(h, r.revMin / 60, r.revMin % 60);
  monoTxt(r.reveilActif ? "ACTIVÉ · TROIS BIPS COURTS" : "DÉSACTIVÉ", 36, 92, 13, r.reveilActif ? BLANC : GRIS);
  chiffres(h, (W - largeurChiffres(h, 18)) / 2, 124, 18, r.reveilActif ? BLANC : GRIS);
  // jours (lundi → dimanche)
  const char *J = "LMMJVSD";
  for (int i = 0; i < 7; i++) {
    char c[2] = {J[i], 0}; int x = 36 + i * 50;
    if (r.jours[i]) rect(x, 236, 40, 2, accent());
    monoTxt(c, x + 20, 230, 13, r.jours[i] ? BLANC : GRIS, CENTRE);
  }
  // deux rangées de deux grandes zones : heures, puis minutes (≈ 14 × 6 mm chacune)
  const char *L[4] = {"HEURE −", "HEURE +", "MIN − 5", "MIN + 5"};
  for (int i = 0; i < 4; i++) { int x = i % 2 ? 210 : 36, y = i < 2 ? 256 : 334; cadre(x, y, 164, 70, GRIS); monoTxt(L[i], x + 82, y + 41, 15, BLANC, CENTRE); }
  cadre(60, 408, 290, 54, r.reveilActif ? BLANC : GRIS); monoTxt(r.reveilActif ? "DÉSACTIVER" : "ACTIVER", W / 2, 442, 18, BLANC, CENTRE);   // rétréci : coins arrondis
}

// Réglages sur la montre : 2 pages de 5 lignes
enum IdReg { R_LUM, R_LUMAUTO, R_CADRAN, R_ACCENT, R_SONS, R_AOD, R_LEVER, R_RETOURNER, R_NDD, R_NUIT, R_ECO, R_RAPPEL, R_IPHONE, R_WIFI, R_RESEAU, NB_REG };
static const char *NOMS_REG[] = {"Luminosité", "Luminosité auto", "Cadran", "Accent couleur", "Sons et vibreur", "Toujours allumé", "Lever pour allumer",
                                 "Retourner = silence", "Ne pas déranger", "Heures de nuit", "Mode économie", "Rappel recharge", "iPhone", "Wi-Fi", "Réseau Wi-Fi"};
static const int Y_REG0 = 62, H_REG = 76, PAR_PAGE = 5;
static const char *valeurReg(int id, char *b) {
  const Reglages &r = S.r;
  switch (id) {
    case R_LUM: snprintf(b, 12, "%d %%", r.lum); return b;
    case R_CADRAN: { static const char *N[][2] = {{"signal", "SIGNAL"}, {"binaire", "BINAIRE"}, {"journee", "JOURNÉE"}, {"lissajous", "LISSAJOUS"}};
      for (auto &n : N) if (!strcmp(n[0], r.cadran)) return n[1]; return "SIGNAL"; }
    case R_ACCENT: return nomAccent();
    case R_SONS: return r.sons && r.vib ? "BIP + VIBREUR" : r.sons ? "BIP" : r.vib ? "VIBREUR" : "SILENCE";
    case R_AOD: return r.aod ? "OUI" : "NON";
    case R_LEVER: return r.lever ? "OUI" : "NON";
    case R_RETOURNER: return r.retourner ? "OUI" : "NON";
    case R_NDD: return r.ndd ? "OUI" : "NON";
    case R_LUMAUTO: return r.lumAuto ? "OUI" : "NON";
    case R_NUIT: if (!r.nuit) return "NON"; snprintf(b, 16, "%d H – %d H", r.nuitDe / 60, r.nuitA / 60); return b;
    case R_ECO: return !strcmp(r.eco, "auto") ? "AUTO 20 %" : !strcmp(r.eco, "oui") ? "OUI" : "NON";
    case R_RAPPEL: if (!r.rappel) return "NON"; snprintf(b, 12, "%d H", r.rappelMin / 60); return b;
    case R_IPHONE: return !r.iphone ? "COUPÉ" : S.iphoneRelie ? "RELIÉ" : "EN ATTENTE";
    case R_WIFI: return !r.wifi ? "NON" : S.wifiRelie ? "OUI" : "PAS RÉGLÉ";
    case R_RESEAU: { int c = reseauChoix(); const char *nom = c < 0 ? (reseauActuel() >= 0 ? reseauNom(reseauActuel()) : "") : reseauNom(c);
      if (c < 0 && !nom[0]) return "AUTO";
      static char rb[24]; snprintf(rb, sizeof rb, c < 0 ? "AUTO · %.11s" : "%.16s", nom);
      for (char *p = rb; *p; p++) *p = toupper((unsigned char)*p); return rb; }
  }
  return "";
}
static void ecranReglages() {
  barre(E_REGLAGES);
  const Reglages &r = S.r; int p = S.pageReglages, nb = (NB_REG + PAR_PAGE - 1) / PAR_PAGE;
  for (int i = 0; i < PAR_PAGE; i++) {
    int id = p * PAR_PAGE + i; if (id >= NB_REG) break;
    int y = Y_REG0 + i * H_REG, yc = y + H_REG / 2; char b[16]; const char *v = valeurReg(id, b);
    bool on = strcmp(v, "NON") && strcmp(v, "COUPÉ");
    interTxt(NOMS_REG[id], 36, yc + 8, 22, BLANC);
    if (id == R_ECO && economie()) monoTxt("ACTIF EN CE MOMENT", 36, yc + 30, 12, battFaible() ? ROUGE : BLANC);
    if (id == R_AOD && r.aod && !aodEffectif()) monoTxt("SUSPENDU (ÉCONOMIE)", 36, yc + 30, 12, ROUGE);
    if (id == R_LEVER) monoTxt(r.lever ? "SINON : TOUCHER L’ÉCRAN" : "TOUCHER L’ÉCRAN POUR ALLUMER", 36, yc + 30, 12, GRIS);
    if (id == R_NDD) { char l[32]; snprintf(l, sizeof l, "DE %02d:%02d À %02d:%02d", r.nddDe / 60, r.nddDe % 60, r.nddA / 60, r.nddA % 60); monoTxt(l, 36, yc + 30, 12, GRIS); }
    if (id == R_LUM) {
      const int lv[3] = {40, 70, 100};
      for (int k = 0; k < 3; k++) { if (lv[k] <= r.lum) raye(270 + k * 16, yc - 13, 12, 26, accent(), 3, 2); else rect(270 + k * 16, yc + 12, 12, 1, FONCE); }
      monoTxt(v, 374, yc + 6, 15, BLANC, DROITE);
    } else if (!strcmp(v, "OUI") || !strcmp(v, "NON")) {
      cadre(318, yc - 15, 56, 30, on ? BLANC : GRIS);
      if (on) raye(346, yc - 11, 24, 22, accent(), 3, 2); else rect(322, yc - 1, 24, 2, GRIS);
      monoTxt(v, 306, yc + 6, 13, on ? BLANC : GRIS, DROITE);
    } else if (id == R_ACCENT) {
      monoTxt(v, 340, yc + 6, 15, BLANC, DROITE);
      if (!strcmp(r.accent, "aucun")) cadre(350, yc - 12, 24, 24, GRIS); else rect(350, yc - 12, 24, 24, accent());
    } else monoTxt(v, 374, yc + 6, 15, on ? BLANC : GRIS, DROITE);
    ligneH(36, 374, y + H_REG);
  }
  char b[24]; snprintf(b, sizeof b, "%d / %d · %s", p + 1, nb, p + 1 < nb ? "SUITE" : "DÉBUT");   // centré : coins arrondis
  monoTxt(b, W / 2, 466, 18, BLANC, CENTRE);
}
static void banniere(uint32_t t) {
  if (S.banniere < 0) return;
  if (t - S.banniereT > 4200) { S.banniere = -1; return; }
  const Notif &n = S.notifs[S.banniere];
  // bloc plein jusqu’à 200 px : il couvre toute l’heure du cadran, rien n’est coupé
  rect(0, 0, W, 200, NOIR); ligneH(0, W, 199, BLANC);
  char b[32]; snprintf(b, sizeof b, "%s · MAINTENANT", n.app); monoTxt(b, 56, 48, 15, GRIS);
  char lt[1][96]; couper(inter(22), n.titre, 300, lt, 1); interTxt(lt[0], 56, 84, 22, BLANC);
  char ls[4][96]; int nl = couper(inter(17), n.texte, 300, ls, 4);
  if (nl > 3) { nl = 3; strncat(ls[2], "…", 95 - strlen(ls[2])); }
  for (int k = 0; k < nl; k++) interTxt(ls[k], 56, 116 + k * 24, 17, GRIS_CLAIR);
}
static void ecranReveilSonne() {
  dessinEffacer();
  monoTxt("RÉVEIL", 36, 60, 15, BLANC);
  char h[6]; hm(h, S.r.revMin / 60, S.r.revMin % 60); chiffres(h, (W - largeurChiffres(h, 20)) / 2, 150, 20, BLANC);
  if (S.r.repousser) { cadre(36, 300, 338, 48, GRIS); monoTxt("REPOUSSER 9 MIN : BOUTON", W / 2, 330, 13, GRIS, CENTRE); }
  cadre(36, 360, 338, 96, BLANC); monoTxt("TOUCHER POUR ARRÊTER", W / 2, 414, 15, BLANC, CENTRE);
}

// ---------- boucle de dessin ----------
bool animationEnCours(uint32_t t) {
  return t < S.actifJusqua || t < S.notifImpulsion || S.reveil.sonne || S.chrono.marche && S.ecran == E_CHRONO && t < S.actifJusqua;
}
void dessinerEcran(uint32_t t) {
  if (animationEnCours(t)) tGele = t;
  dessinEffacer();
  // Retour au cadran seulement après 30 s d’écran éteint : avant, chaque mise en veille (même d’une seconde,
  // montre tenue droite dans la main) ramenait au cadran, d’où « je vais page 2 des réglages et ça revient au cadran » (21/12)
  static uint32_t veilleDepuis = 0;
  if (enVeille(t)) {
    if (!veilleDepuis) veilleDepuis = t;
    if (t - veilleDepuis > 30000) S.ecran = E_CADRAN;
    if (aodEffectif()) cadranRepos();
  } else {
    veilleDepuis = 0;
    switch (S.ecran) {
      case E_CADRAN: cadran(t, tGele); break;
      case E_NOTIFS: ecranNotifs(); break;
      case E_METEO: ecranMeteo(); break;
      case E_TRAM: ecranTram(); break;
      case E_AGENDA: ecranAgenda(); break;
      case E_MINUTEUR: ecranMinuteur(); break;
      case E_MUSIQUE: ecranMusique(); break;
      case E_CHRONO: ecranChrono(t); break;
      case E_REVEIL: ecranReveil(); break;
      case E_REGLAGES: ecranReglages(); break;
      default: break;
    }
    banniere(t);
  }
  if (S.message && t - S.messageT < 1500) {   // message bref (montre retournée…)
    int w = largeur(mono(30), S.message) + 48;
    rect((W - w) / 2, 200, w, 70, NOIR); cadre((W - w) / 2, 200, w, 70, BLANC);
    monoTxt(S.message, W / 2, 246, 30, BLANC, CENTRE);
  } else S.message = nullptr;
  if (S.reveil.sonne) ecranReveilSonne();
}

// ---------- gestes ----------
static void relancer() { S.actifJusqua = millisMontre() + 4000; }
void contact() { S.dernierContact = millisMontre(); S.poignetBaisse = false; relancer(); }
void lireToutesNotifs() { for (int i = 0; i < S.nbNotifs; i++) S.notifs[i].lu = true; }
// écran voisin dans le cycle (boutons, glissés gauche / droite) : les notifications n’en font plus partie,
// on y va en glissant vers le bas depuis le cadran, comme sur l’iPhone (demandé le 21/12)
static bool masque(int i) {
  if (i == E_TRAM) return !S.r.tramActif;
  return i != E_CADRAN && i != E_REGLAGES && (S.r.masques & (1u << i));
}
static int voisin(int de, int sens) {
  int i = de;
  do i = (i + sens + NB_ECRANS) % NB_ECRANS; while (i == E_NOTIFS || masque(i));
  return i;
}
void aller(int i) {
  i = (i + NB_ECRANS) % NB_ECRANS;
  if (masque(i)) return;
  S.tramManuel = false;
  S.ecran = (Ecran)i;
  if (S.ecran == E_NOTIFS) lireToutesNotifs();
  if (S.ecran == E_TRAM) S.tramVoulu = true;   // horaires demandés à l’ouverture de l’écran
  contact();
}
void ecranSuivant() { if (enVeille(millisMontre())) { contact(); return; } aller(S.ecran == E_NOTIFS ? E_CADRAN : voisin(S.ecran, 1)); }
void retourCadran() {
  if (S.reveil.sonne && S.r.repousser) { S.reveil.sonne = false; S.reveil.repousseJusqua = millisMontre() + 9 * 60000; contact(); return; }
  contact(); aller(E_CADRAN);
}
void leverPoignet() {
  if (!S.r.lever || nuitActive()) return;
  contact();
}
void retourner() {
  if (!S.r.retourner) return;
  S.silence = !S.silence;
  if (S.reveil.sonne) S.reveil.sonne = false;
  // retour visible et sensible : on retournait la montre sans le vouloir et « NPD » apparaissait sans explication (21/12)
  S.message = S.silence ? "SILENCE" : "SONS ACTIFS"; S.messageT = millisMontre();
  JOURNAL("%s\n", S.message);
  if (S.silence) vibrer(60); else vibrerSerie(2, 60, 80);
  contact();
}

static void toucherReglage(int id) {
  Reglages &r = S.r; contact();
  switch (id) {
    case R_LUM: r.lum = r.lum >= 100 ? 40 : r.lum >= 70 ? 100 : 70; break;
    case R_CADRAN: { const char *C[] = {"signal", "binaire", "journee", "lissajous"}; int k = 0; for (int i = 0; i < 4; i++) if (!strcmp(C[i], r.cadran)) k = i; strcpy(r.cadran, C[(k + 1) % 4]); break; }
    case R_ACCENT: { int k = 0, n = 7; for (int i = 0; i < n; i++) if (!strcmp(ACCENTS[i].id, r.accent)) k = i; strcpy(r.accent, ACCENTS[(k + 1) % n].id); break; }
    case R_SONS:   // BIP + VIBREUR → BIP → VIBREUR (mode silencieux) → SILENCE
      if (r.sons && r.vib) r.vib = false; else if (r.sons) { r.sons = false; r.vib = true; } else if (r.vib) r.vib = false; else r.sons = r.vib = true;
      if (r.sons) sonBip(1320, 70); if (r.vib) vibrer(120); break;
    case R_AOD: r.aod = !r.aod; break;
    case R_LEVER: r.lever = !r.lever; break;
    case R_RETOURNER: r.retourner = !r.retourner; break;
    case R_NDD: r.ndd = !r.ndd; break;
    case R_ECO: strcpy(r.eco, !strcmp(r.eco, "auto") ? "oui" : !strcmp(r.eco, "oui") ? "non" : "auto"); break;
    case R_RAPPEL: r.rappel = !r.rappel; break;
    case R_LUMAUTO: r.lumAuto = !r.lumAuto; break;
    case R_NUIT: r.nuit = !r.nuit; break;
    case R_IPHONE: r.iphone = !r.iphone; break;
    case R_WIFI: r.wifi = !r.wifi; if (r.wifi) meteoDemander(); break;
    case R_RESEAU: reseauChoisir(reseauSuivant()); return;   // n’est pas un réglage JSON : rien à enregistrer
  }
  reglagesChanges();
}

void toucher(int x, int y, int dx, int dy) {
  uint32_t t = millisMontre();
  if (abs(dx) > 40 && abs(dx) > abs(dy)) { if (!enVeille(t)) aller(S.ecran == E_NOTIFS ? E_CADRAN : voisin(S.ecran, dx < 0 ? 1 : -1)); else contact(); return; }
  if (abs(dy) > 40 && abs(dy) > abs(dx) && enVeille(t) && S.ecran == E_NOTIFS && dy < 0 && !S.reveil.sonne) { aller(E_CADRAN); return; }
  // comme sur l’iPhone : glisser vers le bas sur le cadran = notifications, vers le haut = retour au cadran
  if (abs(dy) > 40 && abs(dy) > abs(dx) && !enVeille(t) && !S.reveil.sonne) {
    if (S.ecran == E_CADRAN && dy > 0) { aller(E_NOTIFS); return; }
    if (S.ecran == E_NOTIFS && dy < 0) { aller(E_CADRAN); return; }
  }
  if (S.reveil.sonne) { S.reveil.sonne = false; contact(); return; }
  if (S.banniere >= 0 && y < 120) { S.banniere = -1; aller(E_NOTIFS); return; }
  if (enVeille(t)) { contact(); return; }   // toucher pour allumer
  switch (S.ecran) {
    case E_REGLAGES:
      if (y < Y_REG0) break;
      if (y >= Y_REG0 + PAR_PAGE * H_REG || abs(dy) > 40) { S.pageReglages = (S.pageReglages + 1) % ((NB_REG + PAR_PAGE - 1) / PAR_PAGE); contact(); return; }
      { int id = S.pageReglages * PAR_PAGE + (y - Y_REG0) / H_REG; if (id < NB_REG) toucherReglage(id); }
      return;
    case E_MUSIQUE:
      if (y > 326 && y < 426 && S.r.iphone) { contact(); amsCommande(x < 143 ? 4 : x > 266 ? 3 : 2); return; }
      break;
    case E_CHRONO:
      if (y > 340 && y < 436) {
        Chrono &C = S.chrono; contact();
        if (x >= 205) { if (C.marche) { C.cumul = tempsChrono(); C.marche = false; } else { C.debutMs = t; C.marche = true; } }
        else if (C.marche) { C.tours[2] = C.tours[1]; C.tours[1] = C.tours[0]; C.tours[0] = tempsChrono(); C.nbTours++; }
        else { C.cumul = 0; C.nbTours = 0; }
        return;
      }
      break;
    case E_REVEIL: {
      Reglages &r = S.r; contact();
      int h = r.revMin / 60, m = r.revMin % 60;
      if (y >= 256 && y < 404) {
        bool plus = x >= 205;
        if (y < 330) h = (h + (plus ? 1 : 23)) % 24; else m = (m + (plus ? 5 : 55)) % 60;
        r.revMin = h * 60 + m; S.reveil.dernierJour = -1; reglagesChanges();
      } else if (y >= 408 && y < 480) { r.reveilActif = !r.reveilActif; reglagesChanges(); }
      return;
    }
    case E_MINUTEUR:
      if (y > 344 && y < 436) {
        Minuteur &M = S.minuteur; contact();
        if (x < 143 && !M.marche) { M.duree = M.duree > 60 ? M.duree - 60 : 60; M.reste = M.duree; }
        else if (x > 266 && !M.marche) { M.duree = M.duree < 99 * 60 ? M.duree + 60 : 99 * 60; M.reste = M.duree; }
        else if (x >= 143 && x <= 266) {
          if (M.marche) { M.reste = resteMinuteur(); M.marche = false; }
          else { if (!M.reste) M.reste = M.duree; M.finMs = t + M.reste * 1000; M.marche = true; }
        }
        return;
      }
      break;
    case E_TRAM:
      if (S.nbArrets && S.heureValide && S.wifiRelie && !economie() && !nuitActive()) {
        S.tramVoulu = true;
        S.tramManuel = true;
      }
      break;
    case E_METEO: meteoDemander(); break;
    default: break;
  }
  contact();
}

// ---------- vie de la montre ----------
void nouvelleNotif(const Notif &n, bool bip, bool allumer) {
  JOURNAL("notif %lu ms : %s « %s » bip %d écran %d\n", (unsigned long)millisMontre(), n.cle, n.titre, bip, allumer);
  bool agenda = !strcmp(n.cle, "cal");
  Notif *liste = agenda ? S.agenda : S.notifs; uint8_t &nb = agenda ? S.nbAgenda : S.nbNotifs;
  for (int i = (nb < NB_NOTIFS ? nb : NB_NOTIFS - 1); i > 0; i--) liste[i] = liste[i - 1];
  liste[0] = n; if (nb < NB_NOTIFS) nb++;
  if (agenda) {   // l’alerte du calendrier passe aussi dans les notifications
    for (int i = (S.nbNotifs < NB_NOTIFS ? S.nbNotifs : NB_NOTIFS - 1); i > 0; i--) S.notifs[i] = S.notifs[i - 1];
    S.notifs[0] = n; if (S.nbNotifs < NB_NOTIFS) S.nbNotifs++;
  }
  struct tm t = maintenant();
  if (nddActif(t) || nuitActive() || !allumer) return;      // listée, sans allumer l’écran ni biper
  S.banniere = 0; S.banniereT = millisMontre(); S.notifImpulsion = millisMontre() + 4000; contact();
  // une courte vibration par défaut, même sans « bip » pour l’appli : sans elle, la notification passait inaperçue
  // (« ça manque de réactivité », 21/12). Bip + double vibration pour les applis réglées sur « bip ».
  if (bip) { if (S.r.sons) sonSerie(2, 1320, 60, 50); if (S.r.vib) vibrerSerie(2, 120, 120); }
  else if (S.r.vib) vibrer(90);
}
void vie() {
  if (masque(S.ecran)) aller(E_CADRAN);
  uint32_t t = millisMontre();
  // minuteur
  Minuteur &M = S.minuteur;
  if (M.marche && resteMinuteur() == 0) { M.marche = false; M.reste = M.duree; if (S.r.sons) { sonBip(1320, 120); sonBip(1760, 180); } if (S.r.vib) vibrerSerie(3, 300, 150); contact(); }
  struct tm d = maintenant();
  if (!S.heureValide) return;
  // réveil : trois bips courts, répétés deux fois (toutes les 20 s) si on ne l’arrête pas
  Reveil &R = S.reveil; int jourSemaine = (d.tm_wday + 6) % 7;
  if (S.r.reveilActif && !R.sonne && S.r.jours[jourSemaine] && d.tm_hour * 60 + d.tm_min == S.r.revMin && R.dernierJour != d.tm_yday) {
    R.sonne = true; R.dernierJour = d.tm_yday; R.debutMs = t; R.bips = 0; contact();
  }
  if (R.repousseJusqua && t > R.repousseJusqua) { R.repousseJusqua = 0; R.sonne = true; R.debutMs = t; R.bips = 0; contact(); }
  if (R.sonne) {
    uint32_t k = (t - R.debutMs) / 20000;
    if (k > 2) R.sonne = false;
    else if (k >= R.bips) { R.bips = k + 1; if (S.r.sons) sonSerie(3, 1100, 80, 100); if (S.r.vib) vibrerSerie(3, 400, 200); contact(); }
  }
  // rappel de recharge
  if (S.r.rappel && S.batt < S.r.seuil && !S.charge && d.tm_hour * 60 + d.tm_min >= S.r.rappelMin && S.rappelJour != d.tm_yday) {
    S.rappelJour = d.tm_yday;
    Notif n; strcpy(n.app, "BATTERIE"); strcpy(n.cle, "batt"); strcpy(n.titre, "Pense à recharger");
    snprintf(n.texte, sizeof n.texte, "Il reste %d %% : la montre ne tiendra pas jusqu’à demain soir.", S.batt);
    n.quand = time(nullptr); nouvelleNotif(n, true);
  }
}
