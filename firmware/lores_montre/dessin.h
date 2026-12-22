// Dessin dans une image en mémoire (PSRAM), envoyée d’un bloc à l’écran.
// Uniquement des rectangles pleins et du texte lissé : aucune lueur, aucun dégradé.
#pragma once
#ifdef LORES_HOTE
#include <stdint.h>
#else
#include <Arduino.h>
#endif
#include "config.h"
#include "police.h"

enum Alignement : uint8_t { GAUCHE, CENTRE, DROITE };

bool dessinDemarrer();             // écran + image en PSRAM
void dessinEnvoyer();              // copie l’image vers l’écran
void dessinEffacer();              // tout en noir
void ecranAllumer(bool oui);       // allume ou éteint la dalle
void ecranLuminosite(uint8_t pourcent);

void rect(int x, int y, int w, int h, uint16_t c);
void cadre(int x, int y, int w, int h, uint16_t c);
void ligneH(int x0, int x1, int y, uint16_t c = TRAIT);
void raye(int x, int y, int w, int h, uint16_t c, int pas = 4, int ep = 2);
void triangle(int x, int y, int h, uint16_t c, int dir = 1);
void onde(int x0, int x1, int yc, float amp, float (*f)(float u, void *ctx), void *ctx, uint16_t c, int ep = 2);

// Texte UTF-8. y = ligne de base, comme dans la maquette (textBaseline alphabetic).
int texte(const Police &p, const char *s, int x, int y, uint16_t c, Alignement a = GAUCHE);
int largeur(const Police &p, const char *s);
// Coupe un texte en lignes d’au plus `largeurMax` px. Renvoie le nombre de lignes écrites.
int couper(const Police &p, const char *s, int largeurMax, char lignes[][96], int maxLignes);

// Raccourcis pour les deux familles de la maquette
const Police &mono(int taille);    // Satoshi, chiffres tabulaires
const Police &inter(int taille);   // Satoshi
int monoTxt(const char *s, int x, int y, int taille, uint16_t c, Alignement a = GAUCHE);
int interTxt(const char *s, int x, int y, int taille, uint16_t c, Alignement a = GAUCHE);

// Gros chiffres pleins : s = échelle de la maquette (taille de police = 5,4 × s), y = haut du bloc.
void chiffres(const char *s, int x, int y, int echelle, uint16_t c);
int largeurChiffres(const char *s, int echelle);
void pixelMelange(int x, int y, uint16_t c, uint8_t a);   // a : 0..15 (bords lissés)
void ecranRepos(bool oui);   // toujours allumé : mode 8 couleurs économe de la dalle
