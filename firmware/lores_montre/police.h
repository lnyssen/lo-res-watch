// Format des polices lissées (4 bits par pixel), voir firmware/outils/polices.py.
#pragma once
#include <stdint.h>

struct Glyphe {
  uint16_t code;     // point de code Unicode
  uint32_t offset;   // début dans le tableau de bits
  uint8_t w, h;      // taille de l’image du glyphe
  int8_t dx; int16_t dy;   // décalage depuis le point d’origine (ligne de base) ; dy sur 16 bits pour les chiffres de 190 px
  uint8_t avance;    // largeur à avancer après le glyphe
};

struct Police {
  const uint8_t *bits;
  const Glyphe *glyphes;
  uint16_t nb;
  uint8_t ascent, descent;
};
