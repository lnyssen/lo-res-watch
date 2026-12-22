// Tactile, boutons, batterie, accéléromètre, horloge sur pile, haut-parleur.
#pragma once
#include <Arduino.h>
#include <time.h>

void materielDemarrer();
void materielTick(bool ecranAllume);     // à appeler souvent : tactile, boutons, gestes, batterie
void heureRegler(time_t utc);            // règle l’horloge système et la RTC
void materielEconomie(bool veille);      // fréquence du processeur, tactile au repos
int batterieMv();                        // tension de la batterie, mV (-1 sans PMU)
int batterieJauge();                     // pourcentage donné par la jauge de l’AXP2101 (pour le journal)
void materielDormir(uint32_t ms);       // sommeil léger, réveil par minuterie, toucher ou bouton
void materielReveils();                 // construction économe : réveil par le toucher et les boutons
