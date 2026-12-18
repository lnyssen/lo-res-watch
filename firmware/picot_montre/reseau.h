// Wi-Fi : heure (NTP), météo (Open-Meteo, sans clé) et tram (API STIB, clé Belgian Mobility).
// Tout tourne dans une tâche à part pour ne jamais figer l’écran.
#pragma once

void reseauDemarrer();
void reseauRelancer();          // nouveau réseau Wi-Fi reçu de l’appli
void reseauTramOublier();       // nouvelle clé STIB ou nouvel arrêt : chercher à nouveau l’arrêt
void reseauMeteoOublierVille();
void reseauAgendaRelire();       // nouveau lien iCal : relire tout de suite // nouvelle ville : chercher à nouveau ses coordonnées
