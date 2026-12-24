// Écrans de la montre glitch. Coordonnées reprises telles quelles de la maquette
// (toile 410 × 502). Aucune lueur, aucun dégradé, aucune bande glitch : les écrans changent net.
#include "ecrans.h"
#include "dessin.h"
#include "polices_arty.h"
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
static const char *NOMS_ECRANS[] = {"CADRAN", "NOTIFS", "MÉTÉO", "CIEL", "AGENDA", "MINUTEUR", "", "CHRONO", "RÉVEIL", "RÉGLAGES"};

// ---------- règles communes ----------
bool battFaible() { return S.batt <= 20; }
bool economie() { return !strcmp(S.r.eco, "oui") || (!strcmp(S.r.eco, "auto") && battFaible()); }
static bool dansPlage(int m, int de, int a) { return de <= a ? (m >= de && m < a) : (m >= de || m < a); }
static int minuteDuJour() { time_t q = time(nullptr); struct tm d; localtime_r(&q, &d); return d.tm_hour * 60 + d.tm_min; }
// Heures de nuit : écran au minimum, pas de toujours allumé ni de poignet levé, notifications en silence,
// Wi-Fi coupé et Bluetooth au ralenti. Le réveil sonne quand même.
bool nuitActive() { return S.heureValide && S.r.nuit && dansPlage(minuteDuJour(), S.r.nuitDe, S.r.nuitA); }
bool aodEffectif() { return S.r.aod && !economie() && !nuitActive(); }
bool nddActif(const struct tm &t) {
  if (S.silence) return true;
  if (!S.r.ndd) return false;
  int m = t.tm_hour * 60 + t.tm_min, de = S.r.nddDe, a = S.r.nddA;
  return de <= a ? (m >= de && m < a) : (m >= de || m < a);
}
static const struct { const char *id, *nom; uint32_t c; } ACCENTS[] = {
  {"corail", "CORAIL", 0xFF7A6E}, {"aucun", "BLANC", 0}, {"violet", "VIOLET", 0x8570FF}, {"bleu", "BLEU", 0x4AA8FF},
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
// écart signé : un contact noté après la lecture de t (dans la même boucle) donnait un écart « négatif »
// lu comme 49 jours, donc une mise en veille immédiate (banc d’essai du 22/12, phase écran allumé)
bool enVeille(uint32_t t) { return S.poignetBaisse || (int32_t)(t - S.dernierContact) > (int32_t)delaiVeille(); }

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
  int x0=xd-tw;
  if (S.charge) {   // en charge : un éclair dessiné en pixels (le « + » ne se comprenait pas)
    static const char *E[] = {"....##", "...##.", "..##..", ".#####", "...##.", "..##..", ".##...", "##...."};
    int xe = x0 - 8 - 12, ye = y - 16;
    for (int r = 0; r < 8; r++) for (int k = 0; k < 6; k++) if (E[r][k] == '#') rect(xe + k * 2, ye + r * 2, 2, 2, c);
    x0 = xe;
  }
  return S.wifiRelie ? wifi(x0 - 8, y) : x0;
}
// NUIT / NPD / ÉCO après le titre, seulement s’il reste la place avant la batterie
static void drapeaux(int x, int xMax, bool nuit, bool npd, bool eco) {
  (void)nuit; (void)npd;   // croissant de lune retiré : il se lisait comme un « C » (Laurent, 22/12)
  if (eco) {
    int w = largeur(mono(T_ENTETE), "ÉCO");
    if (x + w > xMax - 4) return;
    monoTxt("ÉCO", x, Y_ENTETE, T_ENTETE, battFaible() ? ROUGE : BLANC);
  }
}
static void barre(Ecran e) {
  int tw = monoTxt(NOMS_ECRANS[e], 36, Y_ENTETE, T_ENTETE, BLANC);   // sans numéro : en 24 px, « 02 / NOTIFICATIONS » touchait la batterie
  struct tm t = maintenant();
  int xb = batterie(374, Y_ENTETE);
  drapeaux(36 + tw + 10, xb, nuitActive(), nddActif(t), economie());
  ligneH(36, 374, Y_LIGNE_ENTETE);
}

// ---------- le signal : ce que l’onde raconte ----------
enum TypeSignal { CALME, NOTIF, PLUIE, FAIBLE };
static int heurePrevision() {
  const Meteo &m=S.meteo;
  if (!m.valide || m.exemple || !m.maj) return 0;
  long h=time(nullptr)/3600-m.maj/3600;
  return h<0 ? 0 : h>18 ? 18 : (int)h;
}
static float pluieProchaine() {
  int h=heurePrevision();
  return S.meteo.valide ? fmaxf(S.meteo.pluie[h], S.meteo.pluie[h+1]) : 0;
}
static TypeSignal signalType(uint32_t t) {
  if (battFaible()) return FAIBLE;
  (void)t; (void)pluieProchaine;   // version lo-fi (22/12) : ni notifications ni météo dans l’onde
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
      const float *p = S.meteo.pluie + heurePrevision(); float x = u * 11; int i = (int)x; if (i > 11) i = 11; float fr = x - i;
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
  char l[40]; snprintf(l, sizeof l, "A %d · B %d · D %.1f", a, b, dl); virgule(l);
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
// bas des cadrans (version lo-fi du 22/12) : plus de météo ni de notifications, seulement le réveil s’il est actif, centré
static void basSignal(int y) {
  if (!S.r.reveilActif) return;
  char r[6], b[24]; hm(r, S.r.revMin / 60, S.r.revMin % 60); snprintf(b, sizeof b, "RÉVEIL %s", r);
  ligneH(36, 374, y - 8);
  monoTxt(b, W / 2, y + 40, 24, rgb565(0xC8C8C8), CENTRE);
}
static void ligneCentre(const struct tm &d, uint32_t t, int y) {   // même ligne que Signal pour les autres cadrans (21/12)
  TypeSignal sg = signalType(t);
  if (sg != CALME) monoTxt(signalNom(sg), W / 2, y, 24, sg == FAIBLE ? ROUGE : BLANC, CENTRE);
  else ligneSoleil(d, y);
}
// Cadran « simple » (version lo-fi du 22/12) : date, batterie, l’heure en grand, le réveil s’il est actif.
// Rien qui bouge, rien de décoratif.
static void cadranSimple(const struct tm &d) {
  // sans ligne sous l’en-tête ni secondes qui défilent (« oublie ça », Laurent 22/12) : l’heure en très grand
  char b[32];
  snprintf(b, sizeof b, "%s %02d.%02d", JOURS[d.tm_wday], d.tm_mday, d.tm_mon + 1);
  monoTxt(b, 36, Y_ENTETE, T_ENTETE, BLANC);
  batterie(374, Y_ENTETE);
  char h[6]; hm(h, d.tm_hour, d.tm_min);
  int e = 26; while (e > 18 && largeurChiffres(h, e) > W - 40) e--;
  chiffres(h, (W - largeurChiffres(h, e)) / 2, 150, e, BLANC);
  if (S.r.reveilActif) {
    char r[6]; hm(r, S.r.revMin / 60, S.r.revMin % 60); snprintf(b, sizeof b, "RÉVEIL %s", r);
    monoTxt(b, W / 2, 400, 24, rgb565(0xC8C8C8), CENTRE);
  }
}
// ---------- cadrans « Casio arty » (22/12) ----------
// Quatre affiches douces : chiffres lisses (DM Sans, Space Grotesk ou Sora, licence OFL), formes arrondies,
// un seul accent. Rien ne bouge : l’écran se redessine à la minute. Voir docs/superpowers/specs/2026-12-22-casio-arty-design.md
static const uint16_t GRIS_DOUX = 0xB5B6;   // #B4B4B0 environ
static int typoIndex() { return !strcmp(S.r.typo, "space") ? 1 : !strcmp(S.r.typo, "sora") ? 2 : 0; }
static const Police &typoTxt(int t) {   // 24 ou 28 px
  static const Police *P[3][2] = {{&ADM24, &ADM28}, {&ASG24, &ASG28}, {&ASO24, &ASO28}};
  return *P[typoIndex()][t >= 28];
}
static const Police &typoChiffres(int t) {   // 80, 124 ou 190 px
  static const Police *P[3][3] = {{&ADMC80, &ADMC124, &ADMC190}, {&ASGC80, &ASGC124, &ASGC190}, {&ASOC80, &ASOC124, &ASOC190}};
  return *P[typoIndex()][t >= 190 ? 2 : t >= 124 ? 1 : 0];
}
static const char *const JOURS_LONGS[] = {"Dimanche", "Lundi", "Mardi", "Mercredi", "Jeudi", "Vendredi", "Samedi"};
static const char *const JOURS_COURTS[] = {"Dim", "Lun", "Mar", "Mer", "Jeu", "Ven", "Sam"};
// formes lissées : couverture estimée sur 4 × 4 points par pixel
static void formeDouce(int x0, int y0, int x1, int y1, uint16_t c, bool (*dedans)(float, float, const float *), const float *p) {
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
    int n = 0;
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) n += dedans(x + (i + .5f) / 4, y + (j + .5f) / 4, p);
    if (n) pixelMelange(x, y, c, n >= 16 ? 15 : n * 15 / 16);
  }
}
static bool dansPave(float x, float y, const float *p) {   // p : x, y, w, h, rayon
  float r = p[4], cx = fminf(fmaxf(x, p[0] + r), p[0] + p[2] - r), cy = fminf(fmaxf(y, p[1] + r), p[1] + p[3] - r);
  return x >= p[0] && x <= p[0] + p[2] && y >= p[1] && y <= p[1] + p[3] && (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r;
}
static void pave(float x, float y, float w, float h, float r, uint16_t c) {
  float p[5] = {x, y, w, h, r}; formeDouce((int)x, (int)y, (int)ceilf(x + w), (int)ceilf(y + h), c, dansPave, p);
}
static void disque(float cx, float cy, float r, uint16_t c) { pave(cx - r, cy - r, 2 * r, 2 * r, r, c); }
static void enteteArty(const struct tm &d) {
  char b[24]; snprintf(b, sizeof b, "%s %02d.%02d", JOURS_COURTS[d.tm_wday], d.tm_mday, d.tm_mon + 1);
  texte(typoTxt(24), b, 36, 52, BLANC);
  snprintf(b, sizeof b, "%d%%", S.batt);
  texte(typoTxt(24), b, 374, 52, battFaible() ? ROUGE : BLANC, DROITE);
}
static void reveilArty(int y) {
  if (!S.r.reveilActif) return;
  char r[6], b[24]; hm(r, S.r.revMin / 60, S.r.revMin % 60); snprintf(b, sizeof b, "Réveil %s", r);
  texte(typoTxt(24), b, W / 2, y, GRIS_DOUX, CENTRE);
}
static float phaseLune(); static bool dansLune(float, float, const float *); static bool dansAnneau(float, float, const float *);
static void heureSoleil(const struct tm &d, bool matin, char *b);
static void ligneCiel(const struct tm &d, int cx, int y, int taille = 24);
static void titreArty(const char *t) {   // en-tête des écrans : le nom à gauche, la batterie à droite, sans filet
  texte(typoTxt(24), t, 36, 52, BLANC);
  char b[8]; snprintf(b, sizeof b, "%d%%", S.batt);
  texte(typoTxt(24), b, 374, 52, battFaible() ? ROUGE : BLANC, DROITE);
}
static void boutonArty(int x, int y, int w, int h, const char *t, bool plein, uint16_t c = BLANC) {
  if (plein) pave(x, y, w, h, h / 2.f, c);
  else { pave(x, y, w, h, h / 2.f, rgb565(0x262626)); }
  texte(typoTxt(28), t, x + w / 2, y + h / 2 + 10, plein ? NOIR : BLANC, CENTRE);
}
// 1. Affiche du jour : cinq formes tirées de la date, la troisième à l’accent
static void cadranAffiche(const struct tm &d, const char *h) {
  enteteArty(d);
  texte(typoChiffres(124), h, W / 2, 228, BLANC, CENTRE);
  uint32_t g = (d.tm_year + 1900) * 10000u + (d.tm_mon + 1) * 100u + d.tm_mday;
  for (int i = 0; i < 5; i++) {
    g = g * 1103515245u + 12345u; int k = (g >> 16) % 3;
    float x = 62 + i * 60, y = 330; uint16_t c = i == 2 ? accent() : GRIS_DOUX;
    if (k == 0) disque(x + 17, y + 17, 17, c);
    else if (k == 1) pave(x, y, 34, 34, 10, c);
    else pave(x, y + 13, 34, 8, 4, c);
  }
  ligneCiel(d, W / 2, 292);
  reveilArty(436);
}
// 2. Affiche suisse : les heures en haut, les minutes en bas, la date en colonne
static void cadranSuisse(const struct tm &d) {
  char b[24];
  snprintf(b, sizeof b, "%02d", d.tm_hour); texte(typoChiffres(190), b, 30, 210, BLANC);
  snprintf(b, sizeof b, "%02d", d.tm_min); texte(typoChiffres(190), b, 374, 420, BLANC, DROITE);
  pave(36, 252, 104, 10, 5, accent());
  texte(typoTxt(28), JOURS_LONGS[d.tm_wday], 36, 318, BLANC);
  snprintf(b, sizeof b, "%02d.%02d", d.tm_mday, d.tm_mon + 1); texte(typoTxt(28), b, 36, 354, GRIS_DOUX);
  snprintf(b, sizeof b, "%d%%", S.batt); texte(typoTxt(24), b, 374, 58, battFaible() ? ROUGE : GRIS_DOUX, DROITE);
  ligneCiel(d, W / 2, 470);
}
// 3. Grille douce : points ronds espacés, un seul à l’accent (il suit l’heure)
static void cadranGrille(const struct tm &d, const char *h) {
  enteteArty(d);
  int v = d.tm_hour % 28, vy = v / 7, vx = v % 7; if (vy >= 2) vy += 2;   // jamais sous les chiffres (rangées 2 et 3)
  for (int gy = 0; gy < 6; gy++) for (int gx = 0; gx < 7; gx++) {
    bool a = gy == vy && gx == vx;
    disque(55 + gx * 50, 100 + gy * 50, a ? 6 : (gx + gy) % 3 ? 5 : 7, a ? accent() : rgb565(0x2E2E30));
  }
  texte(typoChiffres(124), h, W / 2, 272, BLANC, CENTRE);
  ligneCiel(d, W / 2, 404);
  reveilArty(450);
}
// 4. Lissajous : figure en trait fin tirée de l’heure (a) et des minutes (b)
static void cadranLissajousArty(const struct tm &d, const char *h) {
  // « plus franc » (22/12) : trait de 3 px, presque blanc, peu de boucles (1:2, 2:3 ou 3:4 selon l’heure),
  // la figure tourne doucement avec les minutes
  enteteArty(d);
  int a = d.tm_hour % 3 + 1, bq = a + 1;
  float ph = 1.5707963f + .35f * sinf(d.tm_min * 6.2831853f / 60);   // bouge un peu, sans jamais se replier
  const int N = 1800; uint16_t c = BLANC; const float R = 2.6f;   // trait de 6 px (« plus épais », 22/12)
  for (int k = 0; k < N; k++) {
    float t = k * 6.2831853f / N, x = 205 + 150 * sinf(a * t + ph), y = 210 + 112 * sinf(bq * t);
    for (int yy = (int)(y - R - 1); yy <= (int)(y + R + 1); yy++)
      for (int xx = (int)(x - R - 1); xx <= (int)(x + R + 1); xx++) {
        float dx = xx + .5f - x, dy = yy + .5f - y, cov = R + .5f - sqrtf(dx * dx + dy * dy);
        if (cov > 0) pixelMelange(xx, yy, c, cov >= 1 ? 15 : (uint8_t)(cov * 15));
      }
  }
  texte(typoChiffres(80), h, W / 2, 418, BLANC, CENTRE);
  ligneCiel(d, W / 2, 462);
}static const char *const CADRANS_ID[] = {"affiche", "suisse", "grille", "lissajous"};
static const char *const CADRANS_NOM[] = {"AFFICHE", "SUISSE", "GRILLE", "LISSAJOUS"};
static int cadranIndex() { for (int i = 0; i < 4; i++) if (!strcmp(S.r.cadran, CADRANS_ID[i])) return i; return 0; }
static const char *nomCadran() { return CADRANS_NOM[cadranIndex()]; }

// ---------- écran Ciel : lune et soleil, sobrement (22/12) ----------
static bool dansLune(float x, float y, const float *p) {   // p : cx, cy, r, phase 0..1
  float dx = x - p[0], dy = y - p[1], r = p[2];
  if (dx * dx + dy * dy > r * r) return false;
  float w = sqrtf(r * r - dy * dy), k = cosf(6.2831853f * p[3]);
  return p[3] < .5f ? dx >= w * k : dx <= -w * k;   // croissante : éclairée à droite
}
static bool dansAnneau(float x, float y, const float *p) {
  float d2 = (x - p[0]) * (x - p[0]) + (y - p[1]) * (y - p[1]);
  return d2 <= p[2] * p[2] && d2 >= (p[2] - 1.5f) * (p[2] - 1.5f);
}
static float phaseLune() {   // 0 = nouvelle lune, .5 = pleine lune ; référence : nouvelle lune du 6/1/2000 à 18 h 14 UTC
  double j = (time(nullptr) - 947182440.0) / 86400.0 / 29.530588853;
  return (float)(j - floor(j));
}
static int iconeSoleil(int x, int y, bool lever, float k = 1) {   // style B (choisi le 22/12) : l’horizon et le soleil en point, dessus au lever, dessous au coucher
  pave(x, y - 7 * k, 20 * k, 1.8f * k, .9f * k, GRIS_DOUX);
  disque(x + 10 * k, lever ? y - 13.5f * k : y - .5f * k, 3 * k, GRIS_DOUX);
  return (int)(20 * k);
}
static void lune(float cx, float cy, float r) {
  float m[4] = {cx, cy, r, phaseLune()};
  formeDouce((int)(cx - r - 1), (int)(cy - r - 1), (int)(cx + r + 2), (int)(cy + r + 2), GRIS_DOUX, dansLune, m);
  formeDouce((int)(cx - r - 1), (int)(cy - r - 1), (int)(cx + r + 2), (int)(cy + r + 2), rgb565(0x5A5A58), dansAnneau, m);
}
static void ligneCiel(const struct tm &d, int cx, int y, int taille) {   // ☀ lever, ☀ coucher, lune : une ligne grise
  char lv[12], cc[12]; heureSoleil(d, true, lv); heureSoleil(d, false, cc);
  const Police &p = typoTxt(taille); float k = taille / 24.f;
  int wl = largeur(p, lv), wc = largeur(p, cc), ic = (int)(20 * k), es = (int)(8 * k), gr = (int)(22 * k);
  bool avecLune = taille <= 24;   // sur l’écran Ciel, la grande lune suffit
  int w = ic + es + wl + gr + ic + es + wc + (avecLune ? gr + (int)(19 * k) : 0), x = cx - w / 2;
  x += iconeSoleil(x, y, true, k) + es; texte(p, lv, x, y, GRIS_DOUX); x += wl + gr;
  x += iconeSoleil(x, y, false, k) + es; texte(p, cc, x, y, GRIS_DOUX); x += wc + gr;
  if (avecLune) lune(x + 9 * k, y - 8.5f * k, 8.5f * k);
}
static void ecranCiel() {   // la lune en grand, le lever et le coucher dessous (22/12)
  titreArty("Ciel");
  lune(205, 210, 96);
  struct tm d = maintenant();
  ligneCiel(d, W / 2, 396, 28);
}static void cadran(uint32_t t, uint32_t ta) {
  struct tm d = maintenant();
  {
    char hh[6]; hm(hh, d.tm_hour, d.tm_min);
    switch (cadranIndex()) {
      case 1: cadranSuisse(d); return;
      case 2: cadranGrille(d, hh); return;
      case 3: cadranLissajousArty(d, hh); return;
      default: cadranAffiche(d, hh); return;
    }
  }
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
  if (autre) { ligneCentre(d, t, 364); basSignal(406); return; }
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
  barres24(d, 332, 24);   // descendu : il restait de la place en bas (21/12)
  basSignal(406);
}
static void cadranRepos() {
  // toujours allumé (option, 22/12) : l’heure seule, en gris, dans la typo choisie ; décalée de quelques pixels
  // chaque minute contre le marquage de la dalle (mode économe 8 couleurs)
  struct tm d = maintenant();
  int dx = (d.tm_min % 5 - 2) * 4, dy = (d.tm_min % 3 - 1) * 4;
  char h[6]; hm(h, d.tm_hour, d.tm_min);
  texte(typoChiffres(124), h, W / 2 + dx, 290 + dy, rgb565(0xB4B4B4), CENTRE);
}

// ---------- écrans secondaires ----------
static void heureDe(time_t q, char *b) { struct tm t; localtime_r(&q, &t); hm(b, t.tm_hour, t.tm_min); }
static int detail=-1, debutListe=0;
static Notif lecture;
static void ecranNotifs() {
  barre(E_NOTIFS);
  if(detail>=0) {
    char titre[48]; snprintf(titre,sizeof titre,"%s",lecture.titre); tronquer(inter(22),titre,338);
    monoTxt(lecture.app,36,103,18,GRIS);
    interTxt(titre,36,145,22,BLANC);
    char lignes[11][96]={}; int n=couper(inter(20),lecture.texte,338,lignes,11);
    for(int i=0;i<n;i++) interTxt(lignes[i],36,184+24*i,20,GRIS_CLAIR);
    monoTxt("RETOUR",205,464,18,GRIS,CENTRE); return;
  }
  if(!S.nbNotifs || !S.r.iphone) {
    monoTxt(!S.r.iphone?"IPHONE COUPÉ":S.iphoneRelie?"RIEN DE NEUF":"IPHONE PAS RELIÉ",36,134,24,GRIS);return;
  }
  if(debutListe>=S.nbNotifs) debutListe=0;
  for(int i=0;i<2 && i+debutListe<S.nbNotifs;i++){
    const Notif &n=S.notifs[i+debutListe]; int y=74+i*182;
    char h[6],titre[48],ls[3][96]={}; heureDe(n.quand,h);
    monoTxt(n.app,36,y+25,18,GRIS); monoTxt(h,374,y+25,18,GRIS,DROITE);
    snprintf(titre,sizeof titre,"%s",n.titre); tronquer(inter(22),titre,338);
    interTxt(titre,36,y+62,22,BLANC);
    int nl=couper(inter(20),n.texte,338,ls,3);
    for(int k=0;k<nl;k++) interTxt(ls[k],36,y+94+25*k,20,GRIS_CLAIR);
    if(!i && S.nbNotifs>debutListe+1) ligneH(36,374,y+166,FONCE);
  }
  if(S.nbNotifs>2) monoTxt(debutListe+2<S.nbNotifs?"SUITE":"DÉBUT",205,464,18,GRIS,CENTRE);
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
  if (!m.valide) { monoTxt(!S.r.wifi ? "WI-FI COUPÉ" : nuitActive() ? "MODE NUIT" : S.wifiEchec ? "WI-FI INDISPONIBLE" : m.erreur ? "TOUCHER POUR RÉESSAYER" : "CHARGEMENT…", 36, 100, 14, GRIS); return; }
  char b[48];
  snprintf(b,sizeof b,"%s",m.ville); tronquer(mono(18),b,338);
  monoTxt(b,36,102,18,GRIS);
  snprintf(b,sizeof b,"%d",m.temp); chiffres(b,36,128,18,BLANC);
  monoTxt("°",38+largeurChiffres(b,18),154,24,BLANC);
  interTxt(ciel(m.code),36,251,34,BLANC);
  snprintf(b,sizeof b,"%d° / %d°",m.tmin,m.tmax);
  monoTxt(b,374,196,18,GRIS,DROITE);
  int offset=heurePrevision();
  const float *pluie=m.pluie+offset;
  float pmax = 2; int iP = 0;
  for (int i = 0; i < 12; i++) { if (pluie[i] > pmax) pmax = pluie[i]; if (pluie[i] > pluie[iP]) iP = i; }
  for (int i = 0; i < 12; i++) {
    int x = 36 + i * 28, h = (int)lroundf(pluie[i] / pmax * 56);
    if (h) raye(x, 366 - h, 18, h, BLANC, 3, 2);
    rect(x, 367, 18, 1, FONCE);
  }
  struct tm d = maintenant();
  if (m.maj && !m.exemple) { time_t base=m.maj+offset*3600; localtime_r(&base,&d); }
  for (int k = 0; k <= 9; k += 3) { snprintf(b, sizeof b, "%02dH", (d.tm_hour + k) % 24); monoTxt(b, 36 + k * 28, 394, 12, GRIS); }
  char heure[6]; heureDe(m.maj,heure);
  snprintf(b,sizeof b,"%s · %s",m.erreur || S.wifiEchec || !S.r.wifi?"EN MÉMOIRE":"RELEVÉ",heure);
  monoTxt(b,205,458,18,GRIS,CENTRE);
  if(pluie[iP]<.1f) strcpy(b,"PAS DE PLUIE");
  else snprintf(b,sizeof b,"PLUIE MAX · %.1f MM",pluie[iP]);
  virgule(b); monoTxt(b,36,285,18,GRIS);
}
static void ecranAgendaAlertes() {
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
  if(S.agendaMaj){
    tm dernier={},jour=maintenant();localtime_r(&S.agendaMaj,&dernier);
    if(dernier.tm_yday!=jour.tm_yday || dernier.tm_year!=jour.tm_year){
      monoTxt("AGENDA À ACTUALISER",36,134,24,GRIS);return;
    }
  }
  if (!S.nbRdv) {
    if (S.agendaRelie) { monoTxt("RIEN AUJOURD’HUI", 36, 110, 24, GRIS); return; }
    ecranAgendaAlertes(); return;
  }
  time_t now = time(nullptr); struct tm tn; localtime_r(&now, &tn);
  char b[64];
  int suiv = -1; for (int i = 0; i < S.nbRdv; i++) if (!S.rdv[i].journee && S.rdv[i].debut > now) { suiv = i; break; }
  if (suiv >= 0) {
    const RendezVous &r = S.rdv[suiv]; int dm = (int)((r.debut - now + 59) / 60);
    if (dm < 60) snprintf(b, sizeof b, "DANS %d MIN", dm); else snprintf(b, sizeof b, "DANS %d H %02d", dm / 60, dm % 60);
    // tout en 18 px et plus (« agenda encore peu lisible », 21/12) ; le nom de l’agenda sort de la liste
    monoTxt(b, 36, 104, 18, BLANC);
    char h[6]; heureDe(r.debut, h); chiffres(h, 36, 128, 16, BLANC);
    char ls[2][96]; couper(inter(34), r.titre, 338, ls, 1); interTxt(ls[0], 36, 272, 34, BLANC);
    snprintf(b, sizeof b, "%s", r.lieu[0] ? r.lieu : r.agenda); tronquer(inter(22), b, 338);
    interTxt(b, 36, 302, 22, GRIS_CLAIR);
  } else monoTxt("PLUS RIEN AUJOURD’HUI", 36, 180, 24, GRIS);
  int y = suiv>=0?320:208; ligneH(36, 374, y);
  for (int i = 0; i < S.nbRdv && y + 36 <= 440; i++) {
    const RendezVous &r = S.rdv[i]; if (i == suiv || (!r.journee && r.debut < now)) continue;   // le prochain est déjà en grand au-dessus
    bool passe = !r.journee && r.debut < now; y += 36;
    char h[6]; if (r.journee) strcpy(h, "JOUR"); else heureDe(r.debut, h);
    int lh = monoTxt(h, 36, y, 24, passe ? GRIS : BLANC);
    char t2[48]; strncpy(t2, r.titre, sizeof t2 - 1); t2[sizeof t2 - 1] = 0; tronquer(inter(22), t2, 374 - (36 + lh + 14));
    interTxt(t2, 36 + lh + 14, y, 22, passe ? GRIS : BLANC);
  }

  char releve[6]; heureDe(S.agendaMaj,releve); snprintf(b,sizeof b,"MIS À JOUR À %s",releve);
  monoTxt(b, W / 2, 474, 18, GRIS, CENTRE);   // sous la liste, centré : les coins du bas sont arrondis
}
static uint32_t resteMinuteur() {
  const Minuteur &M = S.minuteur;
  if (!M.marche) return M.reste;
  int32_t r = (int32_t)(M.finMs - millisMontre()); return r > 0 ? (r + 999) / 1000 : 0;
}
static void ecranMinuteur() {
  titreArty("Minuteur");
  const Minuteur &m=S.minuteur; uint32_t r=resteMinuteur(); char b[12];
  hm(b,r/60,r%60); texte(typoChiffres(124),b,W/2,190,m.marche?accent():BLANC,CENTRE);
  for(int i=0;i<8;i++){
    int x=36+i%4*86,y=212+i/4*70;
    bool choisi=m.duree==S.r.minutes[i]*60;
    if(choisi) pave(x+4,y+2,70,52,26,BLANC);
    snprintf(b,sizeof b,"%d",S.r.minutes[i]);
    texte(typoTxt(28),b,x+39,y+38,choisi?NOIR:m.marche?rgb565(0x5A5A58):GRIS_DOUX,CENTRE);
  }
  boutonArty(36,368,338,76,m.marche?"Pause":r<m.duree?"Reprendre":"Démarrer",true,m.marche?BLANC:accent());
}static uint32_t tempsChrono() { const Chrono &C = S.chrono; return C.cumul + (C.marche ? millisMontre() - C.debutMs : 0); }
static void fmtChrono(uint32_t ms, bool dix, char *b) {
  uint32_t s = ms / 1000;
  if (dix) snprintf(b, 16, "%02lu:%02lu,%lu", (unsigned long)(s / 60), (unsigned long)(s % 60), (unsigned long)(ms % 1000 / 100));
  else snprintf(b, 16, "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}
static void ecranChrono(uint32_t t) {
  titreArty("Chrono");
  const Chrono &C = S.chrono; uint32_t ms = tempsChrono(); bool actif = t < S.actifJusqua; char b[16];
  fmtChrono(ms, false, b);
  const Police &P = strlen(b) > 5 ? typoChiffres(80) : typoChiffres(124);
  int lw = largeur(P, b), x0 = (W - lw) / 2 - (actif ? 16 : 0);
  texte(P, b, x0, 190, C.marche ? accent() : BLANC);
  if (actif) { char d[4]; snprintf(d, sizeof d, ",%lu", (unsigned long)(ms % 1000 / 100)); texte(typoTxt(28), d, x0 + lw + 4, 190, GRIS_DOUX); }
  for (int k = 0; k < C.nbTours && k < 3; k++) {
    int y = 252 + k * 30; char l[12]; snprintf(l, sizeof l, "Tour %d", C.nbTours - k);
    texte(typoTxt(24), l, 36, y, GRIS_DOUX); fmtChrono(C.tours[k], true, b); texte(typoTxt(24), b, 374, y, BLANC, DROITE);
  }
  boutonArty(36, 350, 160, 80, C.marche ? "Tour" : "Zéro", false);
  boutonArty(214, 350, 160, 80, C.marche ? "Pause" : "Départ", true, C.marche ? BLANC : accent());
}static void ecranReveil() {
  titreArty("Réveil");
  const Reglages &r = S.r; char h[6]; hm(h, r.revMin / 60, r.revMin % 60);
  texte(typoChiffres(124), h, W / 2, 200, r.reveilActif ? BLANC : rgb565(0x5A5A58), CENTRE);
  for(int i=0;i<7;i++){
    char c[2]={"LMMJVSD"[i],0};int x=55+50*i;
    if(r.jours[i]) disque(x,268,20,BLANC);
    texte(typoTxt(24),c,x,277,r.jours[i]?NOIR:GRIS_DOUX,CENTRE);
  }
  boutonArty(36,366,338,80,r.reveilActif?"Activé":"Désactivé",r.reveilActif,accent());
}// les cinq cadrans, choisis aussi sur la montre (Réglages, dernière ligne), Laurent 22/12
static const char *nomTypo() { return typoIndex() == 1 ? "SPACE" : typoIndex() == 2 ? "SORA" : "DM SANS"; }
static void ecranReglages(){
  titreArty("Réglages");
  const char *lib[]={"Luminosité","Silence","Économie","Cadran","Typo","Couleur","Toujours allumé"};
  char lum[8]; snprintf(lum,sizeof lum,"%d%%",S.r.lum);
  static const char *const TYP[]={"DM Sans","Space","Sora"};
  static const char *const CAD[]={"Affiche","Suisse","Grille","Lissajous"};
  char coul[12]; snprintf(coul,sizeof coul,"%s",nomAccent()); for(char *q=coul+1;*q;q++) *q=tolower(*q);
  const char *val[]={lum,S.silence?"Oui":"Non",!strcmp(S.r.eco,"auto")?"Auto":economie()?"Oui":"Non",CAD[cadranIndex()],TYP[typoIndex()],coul,S.r.aod?"Oui":"Non"};
  for(int i=0;i<7;i++){
    int y=108+i*52;
    texte(typoTxt(24),lib[i],36,y,BLANC);texte(typoTxt(24),val[i],374,y,i==5?accent():GRIS_DOUX,DROITE);
    if(i<6)rect(36,y+20,338,1,rgb565(0x262626));
  }
}static void banniere(uint32_t t) {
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
  texte(typoTxt(28), "Réveil", W / 2, 70, accent(), CENTRE);
  char h[6]; hm(h, S.r.revMin / 60, S.r.revMin % 60); texte(typoChiffres(124), h, W / 2, 230, BLANC, CENTRE);
  if (S.r.repousser) texte(typoTxt(24), "Bouton du bas : +9 min", W / 2, 320, GRIS_DOUX, CENTRE);
  boutonArty(36, 366, 338, 80, "Toucher pour arrêter", true, accent());
}
// ---------- boucle de dessin ----------
bool animationEnCours(uint32_t t) {
  // cadran simple : rien ne bouge, l’écran ne se redessine qu’à chaque seconde (sauf chrono et réveil qui sonne)
  // cadrans « Casio arty » : rien ne bouge, seuls le chrono en marche et le réveil qui sonne s’animent
  if (!S.reveil.sonne && !(S.chrono.marche && S.ecran == E_CHRONO)) return false;
  return t < S.actifJusqua || t < S.notifImpulsion || S.reveil.sonne || S.chrono.marche && S.ecran == E_CHRONO && t < S.actifJusqua;
}
void dessinerEcran(uint32_t t) {
  if (animationEnCours(t)) tGele = t;
  dessinEffacer();
  if (enVeille(t)) {
    if (aodEffectif()) cadranRepos();
  } else {
    switch (S.ecran) {
      case E_CADRAN: cadran(t, tGele); break;
      case E_NOTIFS: ecranNotifs(); break;
      case E_METEO: ecranMeteo(); break;
      case E_CIEL: ecranCiel(); break;
      case E_AGENDA: ecranAgenda(); break;
      case E_MINUTEUR: ecranMinuteur(); break;
      case E_CHRONO: ecranChrono(t); break;
      case E_REVEIL: ecranReveil(); break;
      case E_REGLAGES: ecranReglages(); break;
      default: break;
    }
    banniere(t);
  }
  if (S.message && t - S.messageT < 1500) {   // message bref (montre retournée…)
    int w = largeur(typoTxt(28), S.message) + 64;
    rect(0, 374, W, 100, NOIR);   // bande noire sous la pastille, l’heure reste lisible
    pave((W - w) / 2, 384, w, 70, 35, rgb565(0x1E1E1E));
    texte(typoTxt(28), S.message, W / 2, 429, BLANC, CENTRE);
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
  if (i == E_RESERVE_6) return true;
  return i != E_CADRAN && i != E_REGLAGES && (S.r.masques & (1u << i));
}
static int voisin(int de, int sens) {
  int cycle[9] = {E_CADRAN}, n=1, pos=0;
  for (char c : S.r.ordre) if (c >= '2' && c <= '8' && !masque(c-'0')) cycle[n++]=c-'0';
  if (!masque(E_CIEL)) cycle[n++] = E_CIEL;   // l’écran Ciel ferme le tour (22/12)

  for(int k=0;k<n;k++) if(cycle[k]==de) pos=k;
  return cycle[(pos+sens+n)%n];
}
void journalCycle() {   // tour des écrans au bouton du haut, pour vérifier (journal série)
  JOURNAL("masques %u, ordre %s, cycle :", S.r.masques, S.r.ordre);
  int e = E_CADRAN; do { JOURNAL(" %s", NOMS_ECRANS[e]); e = voisin(e, 1); } while (e != E_CADRAN);
  JOURNAL("\n");
}
void aller(int i) {
  i = (i + NB_ECRANS) % NB_ECRANS;
  if (masque(i)) return;
  detail=-1; debutListe=0;
  S.ecran = (Ecran)i;
  if (S.ecran == E_NOTIFS) lireToutesNotifs();
  contact();
}
void ecranSuivant() {
  if (enVeille(millisMontre())) { JOURNAL("  -> écran éteint : ce bouton rallume seulement (%s)\n", NOMS_ECRANS[S.ecran]); contact(); return; }
  aller(S.ecran == E_NOTIFS ? E_CADRAN : voisin(S.ecran, 1));
  JOURNAL("  -> %s\n", NOMS_ECRANS[S.ecran]);
}
void retourCadran() {
  if (S.reveil.sonne && S.r.repousser) { S.reveil.sonne = false; S.reveil.repousseJusqua = millisMontre() + 9 * 60000; contact(); return; }
  contact(); aller(E_CADRAN); JOURNAL("  -> %s\n", NOMS_ECRANS[S.ecran]);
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
  S.message = S.silence ? "Silence" : "Sons actifs"; S.messageT = millisMontre();
  JOURNAL("%s\n", S.message);
  if (S.silence) vibrer(60); else vibrerSerie(2, 60, 80);
  contact();
}

static void toucherReglage(int id){
  Reglages &r=S.r; contact();
  static const char *const COULEURS[]={"corail","violet","bleu","menthe","ambre","rose","aucun"};
  switch(id){
    case 0:r.lum=r.lum>=100?40:r.lum>=70?100:70;break;
    case 1:S.silence=!S.silence;return;
    case 2:strcpy(r.eco,!strcmp(r.eco,"auto")?"oui":!strcmp(r.eco,"oui")?"non":"auto");break;
    case 3:strcpy(r.cadran,CADRANS_ID[(cadranIndex()+1)%4]);break;
    case 4:strcpy(r.typo,typoIndex()==0?"space":typoIndex()==1?"sora":"dm");break;
    case 5:{int k=0;for(int i=0;i<7;i++)if(!strcmp(r.accent,COULEURS[i]))k=i;strcpy(r.accent,COULEURS[(k+1)%7]);break;}
    case 6:r.aod=!r.aod;break;
    default:return;
  }
  reglagesChanges();
}
void toucher(int x, int y, int dx, int dy) {
  uint32_t t = millisMontre();
  if(S.reveil.sonne){S.reveil.sonne=false;contact();return;}
  if(enVeille(t)){contact();return;}
  if(S.banniere>=0 && y<200 && t-S.banniereT<4200){S.banniere=-1;aller(E_NOTIFS);return;}
  if(abs(dx)>40 || abs(dy)>40){
    if(detail>=0 && S.ecran==E_NOTIFS){detail=-1;contact();return;}
    if(abs(dx)>abs(dy)) aller(S.ecran==E_NOTIFS||S.ecran==E_REGLAGES?E_CADRAN:voisin(S.ecran,dx<0?1:-1));
    else if(S.ecran==E_CADRAN) { if(dy<0) aller(E_REGLAGES); else if(!masque(E_NOTIFS)) aller(E_NOTIFS); }
    else if(S.ecran==E_NOTIFS || S.ecran==E_REGLAGES) aller(E_CADRAN);
    return;
  }
  switch(S.ecran){
    case E_NOTIFS:
      if(detail>=0) detail=-1;
      else if(y>=438) debutListe=debutListe+2<S.nbNotifs?debutListe+2:0;
      else if(y>=74 && S.r.iphone && debutListe+(y-74)/182<S.nbNotifs){
        detail=debutListe+(y-74)/182; lecture=S.notifs[detail];
      }
      break;
    case E_REGLAGES:
      if(y>=74 && y<438) toucherReglage((y-74)/52);
      return;
    case E_CHRONO:
      if (y > 340 && y < 436) {
        Chrono &C = S.chrono; contact();
        if (x >= 205) { if (C.marche) { C.cumul = tempsChrono(); C.marche = false; } else { C.debutMs = t; C.marche = true; } }
        else if (C.marche) { C.tours[2] = C.tours[1]; C.tours[1] = C.tours[0]; C.tours[0] = tempsChrono(); C.nbTours++; }
        else { C.cumul = 0; C.nbTours = 0; }
        return;
      }
      break;
    case E_REVEIL:
      if(y>=360 && y<=450 && x>=36 && x<=374){S.r.reveilActif=!S.r.reveilActif;reglagesChanges();}
      break;
    case E_MINUTEUR: {
      Minuteur &m=S.minuteur;
      if(x<36||x>374) break;
      if(!m.marche && y>=208 && y<348){
        int i=(y-208)/70*4+(x-36)/86;
        m.reste=m.duree=S.r.minutes[i]*60;
      } else if(y>=366 && y<=450){
        if(m.marche){m.reste=resteMinuteur();m.marche=false;}
        else {if(!m.reste)m.reste=m.duree;m.finMs=t+1000*m.reste;m.marche=true;}
      }
      break;
    }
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
// secondes jusqu’au prochain réveil programmé (0 = aucun) : le mode Casio s’y réveille tout seul
uint32_t secondesAvantReveil() {
  if (!S.r.reveilActif || !S.heureValide) return 0;
  struct tm d = maintenant(); int s = d.tm_hour * 3600 + d.tm_min * 60 + d.tm_sec, jour = (d.tm_wday + 6) % 7;
  for (int k = 0; k < 8; k++) {
    if (!S.r.jours[(jour + k) % 7]) continue;
    int dt = k * 86400 + S.r.revMin * 60 - s;
    if (dt > 0) return dt + 2;
  }
  return 0;
}
void vie() {
  if (masque(S.ecran)) aller(E_CADRAN);
  uint32_t t = millisMontre();
  if(S.ecran!=E_CADRAN && enVeille(t) && t-S.dernierContact>30000 &&
    !(S.ecran==E_MINUTEUR && S.minuteur.marche) && !(S.ecran==E_CHRONO && S.chrono.marche)) S.ecran=E_CADRAN;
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
