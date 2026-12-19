#include "ical.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

long icalJours(int y, int m, int d) {   // calendrier civil → jours (H. Hinnant)
  y -= m <= 2; long era = (y >= 0 ? y : y - 399) / 400; unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long)doe - 719468;
}
static void copier(char *d, const char *s, size_t n) {   // copie en retirant les échappements iCal (\, \; \n)
  size_t k = 0;
  for (; *s && k + 1 < n; s++) {
    if (*s == '\\' && s[1]) { s++; d[k++] = (*s == 'n' || *s == 'N') ? ' ' : *s; }
    else d[k++] = *s;
  }
  d[k] = 0;
}
// « 20261218T143000Z », « 20261218T143000 », « 20261218 »
static bool lireDate(const char *v, int &a, int &m, int &j, int &h, int &mi, bool &journee, bool &utc) {
  journee = strlen(v) == 8 || !strchr(v, 'T'); h = mi = 0; utc = false;
  if (sscanf(v, "%4d%2d%2d", &a, &m, &j) != 3) return false;
  if (!journee) { int s; if (sscanf(v + 9, "%2d%2d%2d", &h, &mi, &s) < 2) return false; utc = strchr(v, 'Z') != nullptr; }
  return true;
}

void LecteurIcal::commencer(time_t maintenant) {
  struct tm t; localtime_r(&maintenant, &t);
  aujA = t.tm_year + 1900; aujM = t.tm_mon + 1; aujJ = t.tm_mday; aujWd = (t.tm_wday + 6) % 7;
  aujJours = icalJours(aujA, aujM, aujJ);
  nb = 0; lg = 0; dans = false;
}
void LecteurIcal::source(const char *nom) { strncpy(nomSource, nom, sizeof nomSource - 1); nomSource[sizeof nomSource - 1] = 0; lg = 0; dans = false; }
void LecteurIcal::ligneBrute(const char *l) {
  size_t n = strlen(l); while (n && (l[n - 1] == '\r' || l[n - 1] == '\n')) n--;
  if (n && (l[0] == ' ' || l[0] == '\t')) {           // suite de la ligne précédente
    size_t k = n - 1; if (lg + k >= sizeof tampon) k = sizeof tampon - 1 - lg;
    memcpy(tampon + lg, l + 1, k); lg += k; tampon[lg] = 0; return;
  }
  if (lg) { tampon[lg] = 0; ligne(tampon); }
  lg = n < sizeof tampon ? n : sizeof tampon - 1; memcpy(tampon, l, lg); tampon[lg] = 0;
}
void LecteurIcal::terminer() { if (lg) { ligne(tampon); lg = 0; } }

void LecteurIcal::ligne(const char *l) {
  if (!strcmp(l, "BEGIN:VEVENT")) {
    dans = true; annule = journee = aRrule = exclu = remplace = utc = false; titre[0] = lieu[0] = uid[0] = rrule[0] = 0;
    a0 = m0 = j0 = h0 = mi0 = finA = finM = finJ = 0; return;
  }
  if (!dans) return;
  if (!strcmp(l, "END:VEVENT")) { dans = false; finEvenement(); return; }
  const char *deux = strchr(l, ':'); if (!deux) return;
  const char *v = deux + 1; char nom[24]; size_t k = 0;
  for (const char *p = l; p < deux && *p != ';' && k < sizeof nom - 1; p++) nom[k++] = *p; nom[k] = 0;
  char aujStr[9]; snprintf(aujStr, sizeof aujStr, "%04d%02d%02d", aujA, aujM, aujJ);
  if (!strcmp(nom, "SUMMARY")) copier(titre, v, sizeof titre);
  else if (!strcmp(nom, "LOCATION")) copier(lieu, v, sizeof lieu);
  else if (!strcmp(nom, "UID")) copier(uid, v, sizeof uid);
  else if (!strcmp(nom, "STATUS")) annule = strstr(v, "CANCELLED") != nullptr;
  else if (!strcmp(nom, "RRULE")) { aRrule = true; copier(rrule, v, sizeof rrule); }
  else if (!strcmp(nom, "EXDATE")) { if (strstr(v, aujStr)) exclu = true; }
  else if (!strcmp(nom, "RECURRENCE-ID")) remplace = true;
  else if (!strcmp(nom, "DTSTART")) lireDate(v, a0, m0, j0, h0, mi0, journee, utc);
  else if (!strcmp(nom, "DTEND")) { int h, mi; bool jr, u; lireDate(v, finA, finM, finJ, h, mi, jr, u); }
}

static int valeurRegle(const char *r, const char *cle, int defaut) {
  const char *p = strstr(r, cle); return p ? atoi(p + strlen(cle)) : defaut;
}

void LecteurIcal::finEvenement() {
  if (annule || exclu || !a0 || nb >= (int)(sizeof cand / sizeof cand[0])) return;
  // heure de début convertie en heure locale (une heure UTC peut changer de jour)
  int a = a0, m = m0, j = j0, h = h0, mi = mi0;
  if (utc) {
    time_t q = (time_t)icalJours(a, m, j) * 86400 + h * 3600 + mi * 60; struct tm t; localtime_r(&q, &t);
    a = t.tm_year + 1900; m = t.tm_mon + 1; j = t.tm_mday; h = t.tm_hour; mi = t.tm_min;
  }
  long d0 = icalJours(a, m, j), diff = aujJours - d0;
  bool aujourdhui = false;
  if (!aRrule) {
    aujourdhui = diff == 0;
    if (journee && finA && diff > 0 && aujJours < icalJours(finA, finM, finJ)) aujourdhui = true;   // sur plusieurs jours
  } else if (diff >= 0) {
    int inter = valeurRegle(rrule, "INTERVAL=", 1); if (inter < 1) inter = 1;
    const char *u = strstr(rrule, "UNTIL="); bool fini = false;
    if (u) { int ua, um, uj; if (sscanf(u + 6, "%4d%2d%2d", &ua, &um, &uj) == 3 && icalJours(ua, um, uj) < aujJours) fini = true; }
    int compte = valeurRegle(rrule, "COUNT=", 0);
    if (!fini) {
      if (strstr(rrule, "FREQ=DAILY")) aujourdhui = diff % inter == 0 && (!compte || diff / inter < compte);
      else if (strstr(rrule, "FREQ=WEEKLY")) {
        static const char *J[] = {"MO", "TU", "WE", "TH", "FR", "SA", "SU"};
        const char *bd = strstr(rrule, "BYDAY=");
        bool jourOk = bd ? strstr(bd, J[aujWd]) != nullptr : ((d0 + 3) % 7 + 7) % 7 == aujWd;   // 1/1/1970 = jeudi
        long lundi0 = d0 - (((d0 + 3) % 7) + 7) % 7, lundiAuj = aujJours - aujWd;
        aujourdhui = jourOk && ((lundiAuj - lundi0) / 7) % inter == 0;
      } else if (strstr(rrule, "FREQ=MONTHLY")) aujourdhui = aujJ == j && ((aujA - a) * 12 + aujM - m) % inter == 0;
      else if (strstr(rrule, "FREQ=YEARLY")) aujourdhui = aujJ == j && aujM == m && (aujA - a) % inter == 0;
    }
  }
  if (remplace) aujourdhui = diff == 0;
  if (!aujourdhui) return;
  Candidat &c = cand[nb++];
  c.r.journee = journee;
  c.r.debut = (time_t)aujJours * 86400 + h * 3600 + mi * 60;   // « heure murale » d’aujourd’hui, convertie plus bas
  strncpy(c.r.titre, titre[0] ? titre : "(sans titre)", sizeof c.r.titre - 1); c.r.titre[sizeof c.r.titre - 1] = 0;
  strncpy(c.r.lieu, lieu, sizeof c.r.lieu - 1); c.r.lieu[sizeof c.r.lieu - 1] = 0;
  strncpy(c.r.agenda, nomSource, sizeof c.r.agenda - 1); c.r.agenda[sizeof c.r.agenda - 1] = 0;
  strncpy(c.uid, uid, sizeof c.uid - 1); c.uid[sizeof c.uid - 1] = 0;
  c.remplace = remplace; c.recurrent = aRrule;
}

int LecteurIcal::resultat(RendezVous *out, int max) {
  // un rendez-vous déplacé ou modifié aujourd’hui remplace l’occurrence de la série
  for (int i = 0; i < nb; i++) if (cand[i].remplace)
    for (int k = 0; k < nb; k++) if (k != i && cand[k].recurrent && !strcmp(cand[k].uid, cand[i].uid)) cand[k].r.titre[0] = 0;
  int n = 0;
  for (int i = 0; i < nb && n < max; i++) {
    if (!cand[i].r.titre[0]) continue;
    RendezVous r = cand[i].r;
    // heure murale → instant : on retire le décalage local du jour
    struct tm t = {}; time_t mur = r.debut; gmtime_r(&mur, &t); t.tm_isdst = -1; r.debut = mktime(&t);
    int k = n++; while (k > 0 && (out[k - 1].journee < r.journee || (out[k - 1].journee == r.journee && out[k - 1].debut > r.debut))) { out[k] = out[k - 1]; k--; }
    out[k] = r;
  }
  return n;
}
