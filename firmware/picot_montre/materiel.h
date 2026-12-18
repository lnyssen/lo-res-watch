// Tactile, boutons, batterie, accéléromètre, horloge sur pile, haut-parleur.
#pragma once
#include <Arduino.h>
#include <time.h>

void materielDemarrer();
void materielTick(bool ecranAllume);     // à appeler souvent : tactile, boutons, gestes, batterie
void heureRegler(time_t utc);            // règle l’horloge système et la RTC
void materielEconomie(bool veille);      // fréquence du processeur, tactile au repos
