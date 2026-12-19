// Lecture d’un agenda au format iCal (lien privé Google ou Outlook), ligne par ligne,
// sans charger tout le fichier : on ne garde que les rendez-vous d’aujourd’hui.
// Gère : rendez-vous simples, journées entières, répétitions DAILY / WEEKLY / MONTHLY / YEARLY
// (INTERVAL, BYDAY, UNTIL, COUNT pour DAILY), EXDATE, rendez-vous déplacés (RECURRENCE-ID), annulés.
// Approximation : une heure avec TZID est lue comme heure de Bruxelles.
#pragma once
#include "etat.h"

class LecteurIcal {
 public:
  void commencer(time_t maintenant);           // vide la liste du jour
  void source(const char *nom);                // nom de l’agenda lu (Perso, Famille…)
  void ligneBrute(const char *l);              // une ligne telle que lue (gère le pliage RFC 5545)
  void terminer();                             // dernière ligne
  int resultat(RendezVous *out, int max);      // rendez-vous du jour triés (journées entières d’abord)

 private:
  void ligne(const char *l);
  void finEvenement();
  struct Candidat { RendezVous r; char uid[64]; bool remplace; bool recurrent; };
  Candidat cand[24]; int nb = 0;
  char tampon[512]; int lg = 0; char nomSource[16] = "";
  // évènement en cours
  bool dans = false, annule = false, journee = false, aRrule = false, exclu = false, remplace = false, utc = false;
  int a0 = 0, m0 = 0, j0 = 0, h0 = 0, mi0 = 0, finA = 0, finM = 0, finJ = 0;
  char titre[48], lieu[32], uid[64], rrule[160];
  int aujA = 0, aujM = 0, aujJ = 0, aujWd = 0;   // aujourd’hui (local), lundi = 0
  long aujJours = 0;
};

long icalJours(int a, int m, int j);   // jours depuis le 1/1/1970
