// Bluetooth : service Lo-Res (appli compagnon), notifications iPhone (ANCS),
// heure de l’iPhone (Current Time Service).
#pragma once
#include <Arduino.h>

void bleDemarrer();
void bleTick();            // dans loop() : traite ce qui est arrivé par Bluetooth
void bleEtatChange();      // batterie, câble ou iPhone ont changé : prévenir l’appli
void bleReglagesChanges(); // réglage changé sur la montre : renvoyer le JSON à l’appli
void bleCouper();          // banc d’essai : arrête le Bluetooth jusqu’au redémarrage
void bleEcran(bool allume);   // rythme lent du Bluetooth quand l’écran est éteint
