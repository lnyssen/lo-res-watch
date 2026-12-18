// Réglages : lecture et écriture du JSON de compagnon/PROTOCOLE.md, sauvegarde en flash (NVS).
#include "reglages.h"
#include "ecrans.h"
#include <ArduinoJson.h>
#include <Preferences.h>

static Preferences prefs;

static uint16_t lireHeure(const char *s, uint16_t defaut) {
  int h, m; if (s && sscanf(s, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) return h * 60 + m;
  return defaut;
}
static void ecrireHeure(char *b, uint16_t m) { snprintf(b, 6, "%02d:%02d", m / 60, m % 60); }
template <size_t N> static void copier(char (&d)[N], JsonVariantConst v) { if (v.is<const char *>()) { strncpy(d, v.as<const char *>(), N - 1); d[N - 1] = 0; } }

bool reglagesDepuisJson(const char *json, size_t n) {
  JsonDocument doc;
  if (deserializeJson(doc, json, n)) return false;
  Reglages &r = S.r;
  copier(r.cadran, doc["cadran"]); copier(r.accent, doc["accent"]);
  if (doc["accentPerso"].is<const char *>()) { const char *c = doc["accentPerso"]; if (c[0] == '#') r.accentPerso = strtoul(c + 1, nullptr, 16); }
  if (!doc["secondes"].isNull()) r.secondes = doc["secondes"];
  if (!doc["meteoCadran"].isNull()) r.meteoCadran = doc["meteoCadran"];
  if (!doc["notifCadran"].isNull()) r.notifCadran = doc["notifCadran"];
  if (!doc["lum"].isNull()) r.lum = constrain((int)doc["lum"], 5, 100);
  if (!doc["sons"].isNull()) r.sons = doc["sons"];
  if (!doc["aod"].isNull()) r.aod = doc["aod"];
  if (!doc["lever"].isNull()) r.lever = doc["lever"];
  if (!doc["veille"].isNull()) r.veille = constrain(atoi(doc["veille"].as<String>().c_str()), 3, 60);
  if (!doc["retourner"].isNull()) r.retourner = doc["retourner"];
  if (!doc["ndd"].isNull()) r.ndd = doc["ndd"];
  r.nddDe = lireHeure(doc["nddDe"], r.nddDe); r.nddA = lireHeure(doc["nddA"], r.nddA);
  copier(r.eco, doc["eco"]);
  if (!doc["reveilActif"].isNull()) r.reveilActif = doc["reveilActif"];
  r.revMin = lireHeure(doc["revH"], r.revMin);
  if (doc["jours"].is<JsonArrayConst>()) { int i = 0; for (JsonVariantConst j : doc["jours"].as<JsonArrayConst>()) if (i < 7) r.jours[i++] = j.as<int>() ? 1 : 0; }
  if (!doc["repousser"].isNull()) r.repousser = doc["repousser"];
  if (!doc["rappel"].isNull()) r.rappel = doc["rappel"];
  r.rappelMin = lireHeure(doc["rappelH"], r.rappelMin);
  if (!doc["seuil"].isNull()) r.seuil = constrain((int)doc["seuil"], 5, 80);
  if (!doc["tramActif"].isNull()) r.tramActif = doc["tramActif"];
  copier(r.tramArret, doc["tramArret"]); copier(r.tramLigne, doc["tramLigne"]); copier(r.tramSens, doc["tramSens"]);
  if (!doc["tramMarche"].isNull()) r.tramMarche = constrain((int)doc["tramMarche"], 0, 30);
  if (!doc["iphone"].isNull()) r.iphone = doc["iphone"];
  if (!doc["wifi"].isNull()) r.wifi = doc["wifi"];
  return true;
}

size_t reglagesVersJson(char *out, size_t max) {
  const Reglages &r = S.r; JsonDocument doc; char b[8];
  doc["cadran"] = r.cadran; doc["accent"] = r.accent;
  snprintf(b, sizeof b, "#%06lx", (unsigned long)r.accentPerso); doc["accentPerso"] = b;
  doc["secondes"] = r.secondes; doc["meteoCadran"] = r.meteoCadran; doc["notifCadran"] = r.notifCadran;
  doc["lum"] = r.lum; doc["sons"] = r.sons; doc["aod"] = r.aod; doc["lever"] = r.lever;
  doc["veille"] = String(r.veille); doc["retourner"] = r.retourner; doc["ndd"] = r.ndd;
  ecrireHeure(b, r.nddDe); doc["nddDe"] = String(b); ecrireHeure(b, r.nddA); doc["nddA"] = String(b);
  doc["eco"] = r.eco; doc["reveilActif"] = r.reveilActif;
  ecrireHeure(b, r.revMin); doc["revH"] = String(b);
  JsonArray j = doc["jours"].to<JsonArray>(); for (int i = 0; i < 7; i++) j.add(r.jours[i]);
  doc["repousser"] = r.repousser; doc["rappel"] = r.rappel;
  ecrireHeure(b, r.rappelMin); doc["rappelH"] = String(b); doc["seuil"] = r.seuil;
  doc["tramActif"] = r.tramActif; doc["tramArret"] = r.tramArret; doc["tramLigne"] = r.tramLigne; doc["tramSens"] = r.tramSens; doc["tramMarche"] = r.tramMarche;
  doc["iphone"] = r.iphone; doc["wifi"] = r.wifi;
  return serializeJson(doc, out, max);
}

void reglagesCharger() {
  prefs.begin("picot", true);
  String j = prefs.getString("reglages", "");
  prefs.end();
  if (j.length()) reglagesDepuisJson(j.c_str(), j.length());
}
void reglagesSauver() {
  char b[700]; size_t n = reglagesVersJson(b, sizeof b);
  prefs.begin("picot", false); prefs.putString("reglages", String(b).substring(0, n)); prefs.end();
}

String secretLire(const char *cle) { prefs.begin("picot", true); String v = prefs.getString(cle, ""); prefs.end(); return v; }
void secretEcrire(const char *cle, const String &v) { prefs.begin("picot", false); prefs.putString(cle, v); prefs.end(); }
