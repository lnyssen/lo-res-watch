// Wi-Fi : heure (NTP), météo (Open-Meteo, sans clé) et tram (API STIB, clé Belgian Mobility).
// Tout tourne dans une tâche à part pour ne jamais figer l’écran.
#pragma once

void reseauDemarrer();
void reseauRelancer();          // nouveau réseau Wi-Fi reçu de l’appli
#define NB_WIFI 5               // réseaux Wi-Fi enregistrés (maison, travail…) : la montre prend le meilleur disponible
const char *reseauNom(int i);   // nom du réseau enregistré à l’emplacement i ("" si vide)
int reseauChoix();               // -1 = auto
void reseauChoisir(int n);
int reseauSuivant();
int reseauActuel();              // emplacement du réseau relié, -1 sinon
void reseauTramOublier();       // nouvelle clé STIB ou nouvel arrêt : chercher à nouveau l’arrêt
void reseauMeteoOublierVille();
void reseauAgendaRelire();       // nouveau lien iCal : relire tout de suite // nouvelle ville : chercher à nouveau ses coordonnées
