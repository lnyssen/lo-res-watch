// Les écrans de la montre, portés de la maquette montre/picot-montre-glitch.html.
#pragma once
#include "etat.h"

void dessinerEcran(uint32_t t);          // dessine l’écran courant (ou la veille) dans l’image
bool animationEnCours(uint32_t t);       // vrai si l’image change plus d’une fois par seconde
bool enVeille(uint32_t t);

// Gestes
uint32_t secondesAvantReveil();           // mode Casio : réveil programmé suivant
void redemarrerMontre();                 // sur la montre : ESP.restart()
void appuiLongHaut();                    // bouton du haut maintenu 2 s : en mode Casio, ouvre le Bluetooth 3 min
void contact();                          // un geste : rallume, relance l’animation 4 s
void aller(int ecran);
void ecranSuivant();
void retourCadran();
void toucher(int x, int y, int dx, int dy); // appui relâché (dx, dy = glissement)
void leverPoignet();
void retourner();

// Vie : minuteur, réveil, rappel de recharge (appelé ~10 fois par seconde)
void vie();
void nouvelleNotif(const Notif &n, bool bip, bool allumer = true);   // allumer : l’appli peut allumer l’écran
void lireToutesNotifs();

// Fourni par la montre (materiel.cpp, ble.cpp, reseau.cpp) ou par l’aperçu sur ordinateur
void sonBip(int freq, int ms);
void sonSerie(int nb, int freq, int ms, int pause);
void vibrer(int ms);
void vibrerSerie(int nb, int ms, int pause);
void reglagesChanges();                   // sauver en flash + prévenir l’appli
void meteoDemander();
const char *reseauNom(int i);             // réseaux Wi-Fi enregistrés (reseau.cpp)
int reseauChoix();                        // -1 = auto
void reseauChoisir(int n);
int reseauSuivant();
int reseauActuel();
void journalCycle();
