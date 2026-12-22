#include "dessin.h"
#include "polices.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#ifdef LORES_HOTE
// Compilation sur ordinateur (aperçus PNG) : l’image vit dans un simple tableau.
#include <stdlib.h>
uint16_t *fb = nullptr;
bool dessinDemarrer() {
  fb = (uint16_t *)calloc(LCD_W * LCD_H, 2);
  return fb != nullptr;
}
void dessinEnvoyer() {}
void ecranAllumer(bool) {}
void ecranRepos(bool) {}
void ecranLuminosite(uint8_t) {}
#else
#include <Arduino_GFX_Library.h>
static Arduino_DataBus *bus = nullptr;
static Arduino_CO5300 *dalle = nullptr;
static Arduino_Canvas *toile = nullptr;
static uint16_t *fb = nullptr;
static bool allume = true;

bool dessinDemarrer() {
#ifdef LORES_ECONOME
  // bus partagé : il n’est pris que pendant un envoi, sinon il bloque le sommeil léger automatique
  bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3, true);
#else
  bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
#endif
  // mêmes arguments que l’exemple Waveshare 01_HelloWorld (décalage de colonne 22)
  dalle = new Arduino_CO5300(bus, LCD_RESET, 0, LCD_W, LCD_H, LCD_DECALAGE_COL, 0, 0, 0);
  toile = new Arduino_Canvas(LCD_W, LCD_H, dalle);
  if (!toile->begin()) return false;   // l’image (410 × 502 × 2 octets) va en PSRAM
  fb = toile->getFramebuffer();
  if (!fb) return false;
  toile->fillScreen(NOIR);
  toile->flush();
  return true;
}
// Envoyer l’image entière prend ~54 ms (410 × 502 × 2 octets en QSPI) : on garde une copie de
// la dernière image envoyée et on n’envoie que la bande de lignes qui a changé (17 ms mesurés sur la montre).
static uint16_t *envoye = nullptr;
static bool toutRenvoyer = true;
static bool repos = false;   // dalle en mode « idle » (toujours allumé)
void dessinEnvoyer() {
  if (!allume) return;
  if (!envoye) envoye = (uint16_t *)ps_malloc(LCD_W * LCD_H * 2);
  if (!envoye) { toile->flush(); return; }                 // pas de mémoire : envoi complet
  int y0 = 0, y1 = LCD_H - 1;
  if (!toutRenvoyer) {
    const size_t ligne = LCD_W * 2;
    while (y0 < LCD_H && !memcmp(fb + y0 * LCD_W, envoye + y0 * LCD_W, ligne)) y0++;
    if (y0 == LCD_H) return;                                // rien n’a changé
    while (y1 > y0 && !memcmp(fb + y1 * LCD_W, envoye + y1 * LCD_W, ligne)) y1--;
    y0 &= ~1; if (!(y1 & 1)) y1++; if (y1 >= LCD_H) y1 = LCD_H - 1;   // la dalle CO5300 veut des fenêtres paires
  }
  toutRenvoyer = false;
  dalle->draw16bitRGBBitmap(0, y0, fb + y0 * LCD_W, LCD_W, y1 - y0 + 1);
  memcpy(envoye + y0 * LCD_W, fb + y0 * LCD_W, (y1 - y0 + 1) * LCD_W * 2);
}
void ecranAllumer(bool oui) {
  if (oui == allume) return;
  allume = oui;
  if (oui) toutRenvoyer = true;
  if (oui) { dalle->displayOn(); bus->sendCommand(0x38); repos = false; } else dalle->displayOff();
}
// Toujours allumé : mode « idle » de la dalle (commande 0x39 du standard MIPI) : 8 couleurs et rafraîchissement
// interne ralenti, nettement moins gourmand (discussion Waveshare, issue n° 6). 0x38 pour revenir aux couleurs.
void ecranRepos(bool oui) {
  if (oui == repos || !allume) return;
  repos = oui;
  bus->sendCommand(oui ? 0x39 : 0x38);
  toutRenvoyer = true;
}
void ecranLuminosite(uint8_t pourcent) {
  if (pourcent > 100) pourcent = 100;
  dalle->setBrightness((uint8_t)(pourcent * 255 / 100));
}
#endif

void dessinEffacer() { memset(fb, 0, LCD_W * LCD_H * 2); }

void rect(int x, int y, int w, int h, uint16_t c) {
  if (w <= 0 || h <= 0) return;
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
  int x1 = x + w > LCD_W ? LCD_W : x + w, y1 = y + h > LCD_H ? LCD_H : y + h;
  for (int yy = y0; yy < y1; yy++) {
    uint16_t *l = fb + yy * LCD_W;
    for (int xx = x0; xx < x1; xx++) l[xx] = c;
  }
}
void cadre(int x, int y, int w, int h, uint16_t c) {
  rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
void ligneH(int x0, int x1, int y, uint16_t c) { rect(x0, y, x1 - x0, 1, c); }
void raye(int x, int y, int w, int h, uint16_t c, int pas, int ep) {
  for (int k = 0; k < h; k += pas) rect(x, y + k, w, ep < h - k ? ep : h - k, c);
}
void triangle(int x, int y, int h, uint16_t c, int dir) {
  for (int k = 0; k < h; k += 2) {
    int w = (int)lroundf(h / 2.0f - fabsf(h / 2.0f - k)) + 1;
    rect(dir > 0 ? x : x - w, y + k, w, 2, c);
  }
}
void onde(int x0, int x1, int yc, float amp, float (*f)(float, void *), void *ctx, uint16_t c, int ep) {
  bool premier = true; int py = 0;
  for (int x = x0; x <= x1; x += 2) {
    int y = (int)lroundf(yc - amp * f((float)(x - x0) / (float)(x1 - x0), ctx));
    if (!premier && abs(y - py) > ep) rect(x, y < py ? y : py, ep, abs(y - py) + ep, c);
    else rect(x, y, 2, ep, c);
    py = y; premier = false;
  }
}

// ---------- texte ----------
static uint32_t lireUtf8(const char *&s) {
  uint8_t c = (uint8_t)*s++;
  if (c < 0x80) return c;
  int n = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0;
  uint32_t cp = c & (0x3F >> n);
  while (n-- && (*s & 0xC0) == 0x80) cp = (cp << 6) | ((uint8_t)*s++ & 0x3F);
  return cp;
}
static const Glyphe *trouver(const Police &p, uint32_t cp) {
  int a = 0, b = p.nb - 1;
  while (a <= b) {
    int m = (a + b) / 2;
    if (p.glyphes[m].code == cp) return &p.glyphes[m];
    if (p.glyphes[m].code < cp) a = m + 1; else b = m - 1;
  }
  return nullptr;
}
// remplace un caractère absent par un voisin lisible
static const Glyphe *glyphePour(const Police &p, uint32_t cp) {
  const Glyphe *g = trouver(p, cp);
  if (g) return g;
  switch (cp) {
    case 0x2018: case 0x2019: case 0x02BC: cp = '\''; break;
    case 0x201C: case 0x201D: cp = '"'; break;
    case 0x2013: case 0x2014: case 0x2212: cp = '-'; break;
    case 0x0394: cp = 'D'; break;
    case 0x00A0: case 0x202F: cp = ' '; break;
    default: cp = '?';
  }
  g = trouver(p, cp);
  return g ? g : trouver(p, ' ');
}
static inline uint16_t melange(uint16_t fond, uint16_t c, uint8_t a /*0..15*/) {
  if (a >= 15) return c;
  uint32_t r = (((c >> 11) & 31) * a + ((fond >> 11) & 31) * (15 - a)) / 15;
  uint32_t g = (((c >> 5) & 63) * a + ((fond >> 5) & 63) * (15 - a)) / 15;
  uint32_t b = ((c & 31) * a + (fond & 31) * (15 - a)) / 15;
  return (uint16_t)((r << 11) | (g << 5) | b);
}
void pixelMelange(int x, int y, uint16_t c, uint8_t a) {
  if (!a || x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
  uint16_t *px = fb + y * LCD_W + x; *px = melange(*px, c, a);
}
int largeur(const Police &p, const char *s) {
  int w = 0;
  while (*s) { const Glyphe *g = glyphePour(p, lireUtf8(s)); if (g) w += g->avance; }
  return w;
}
int texte(const Police &p, const char *s, int x, int y, uint16_t c, Alignement a) {
  int w = largeur(p, s);
  if (a == CENTRE) x -= w / 2; else if (a == DROITE) x -= w;
  while (*s) {
    const Glyphe *g = glyphePour(p, lireUtf8(s));
    if (!g) continue;
    const uint8_t *bits = p.bits + g->offset;
    for (int j = 0; j < g->h; j++) {
      int yy = y + g->dy + j; if (yy < 0 || yy >= LCD_H) continue;
      for (int i = 0; i < g->w; i++) {
        int k = j * g->w + i, xx = x + g->dx + i;
        uint8_t v = (k & 1) ? (bits[k >> 1] & 0x0F) : (bits[k >> 1] >> 4);
        if (!v || xx < 0 || xx >= LCD_W) continue;
        uint16_t *px = fb + yy * LCD_W + xx;
        *px = melange(*px, c, v);
      }
    }
    x += g->avance;
  }
  return w;
}
int couper(const Police &p, const char *s, int largeurMax, char lignes[][96], int maxLignes) {
  int n = 0; char cour[96] = ""; char mot[96];
  const char *q = s;
  while (*q && n < maxLignes) {
    int k = 0;
    while (*q == ' ') q++;
    while (*q && *q != ' ' && *q != '\n' && k < 95) mot[k++] = *q++;
    mot[k] = 0;
    char essai[192];
    snprintf(essai, sizeof essai, "%s%s%s", cour, cour[0] ? " " : "", mot);
    if (cour[0] && largeur(p, essai) > largeurMax) {
      strncpy(lignes[n++], cour, 95); lignes[n - 1][95] = 0;
      strncpy(cour, mot, 95); cour[95] = 0;
    } else { strncpy(cour, essai, 95); cour[95] = 0; }
    if (*q == '\n') { q++; if (n < maxLignes) { strncpy(lignes[n++], cour, 95); cour[0] = 0; } }
  }
  if (cour[0] && n < maxLignes) { strncpy(lignes[n++], cour, 95); lignes[n - 1][95] = 0; }
  return n;
}

const Police &mono(int t) {
  // 18 px minimum : 15 px restait trop petit au poignet (essai du 21/12)
  if (t <= 20) return M18; if (t <= 26) return M24; if (t <= 36) return M30; return M44;
}
const Police &inter(int t) {
  if (t <= 20) return I20; if (t <= 26) return I22; return I34;
}
int monoTxt(const char *s, int x, int y, int t, uint16_t c, Alignement a) { return texte(mono(t), s, x, y, c, a); }
int interTxt(const char *s, int x, int y, int t, uint16_t c, Alignement a) { return texte(inter(t), s, x, y, c, a); }

static const Police &grosChiffres(int e) {
  if (e <= 10) return D54; if (e <= 12) return D65; if (e <= 16) return D86; if (e <= 18) return D97; return D108;
}
void chiffres(const char *s, int x, int y, int e, uint16_t c) {
  texte(grosChiffres(e), s, x, y + (int)lroundf(e * 5.4f * 0.7f), c);
}
int largeurChiffres(const char *s, int e) { return largeur(grosChiffres(e), s); }
