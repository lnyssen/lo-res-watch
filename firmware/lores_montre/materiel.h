// Tactile, boutons, batterie, accéléromètre, horloge sur pile, haut-parleur.
#pragma once
#include <Arduino.h>
#include <time.h>

void materielDemarrer();
void materielTick(bool ecranAllume);     // à appeler souvent : tactile, boutons, gestes, batterie
void heureRegler(time_t utc);            // règle l’horloge système et la RTC
void materielEconomie(bool veille);      // fréquence du processeur, tactile au repos
int batterieMv();                        // tension de la batterie, mV (-1 sans PMU)
bool pmuPresente();                     // la PMU a répondu au démarrage
bool batterieEnCharge();                // câble branché
int batterieJauge();                     // pourcentage donné par la jauge de l’AXP2101 (pour le journal)
void materielSommeilProfond(uint32_t secondes);   // mode Casio (0 = pas de réveil programmé)
void materielDormir(uint32_t ms);       // sommeil léger, réveil par minuterie, toucher ou bouton
