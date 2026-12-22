// Réglages : lecture et écriture du JSON de compagnon/PROTOCOLE.md, sauvegarde en flash (NVS).
#include "reglages.h"
#include "ecrans.h"
#include "reseau.h"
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
  copier(r.cadran, doc["cadran"]); copier(r.accent, doc["accent"]); copier(r.typo, doc["typo"]);
  if (doc["accentPerso"].is<const char *>()) { const char *c = doc["accentPerso"]; if (c[0] == '#') r.accentPerso = strtoul(c + 1, nullptr, 16); }
  if (!doc["secondes"].isNull()) r.secondes = doc["secondes"];
  if (!doc["meteoCadran"].isNull()) r.meteoCadran = doc["meteoCadran"];
  if (!doc["notifCadran"].isNull()) r.notifCadran = doc["notifCadran"];
  if (!doc["lum"].isNull()) r.lum = constrain((int)doc["lum"], 5, 100);
  if (!doc["sons"].isNull()) r.sons = doc["sons"];
  if (!doc["vib"].isNull()) r.vib = doc["vib"];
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
  if (doc["min"].size()==8) for(int i=0;i<8;i++){
    int v=doc["min"][i].as<int>(); if(v>=1 && v<=99) r.minutes[i]=v;
  }
  const char *ordre = doc["o"] | "";
  // Conserver l’ordre mémorisé par les versions précédentes.
  char cycle[6]={};
  unsigned bits=0, compte=0;
  for (; *ordre && compte<5; ++ordre) {
    if (!strchr("24578",*ordre)) continue;
    bits |= 1u << (*ordre-'0');
    cycle[compte++]=*ordre;
  }
  if(bits==0x1b4) strcpy(r.ordre,cycle);
  if (doc["m"].is<uint16_t>()) r.masques = doc["m"].as<uint16_t>() & 0x1be;   // bit 3 : écran Ciel
  // « nuit » : "23:00-07:00", "" = désactivé
  if (doc["nuit"].is<const char *>()) { const char *p = doc["nuit"]; r.nuit = p[0]; if (p[0] && strlen(p) >= 11) { r.nuitDe = lireHeure(p, r.nuitDe); r.nuitA = lireHeure(p + 6, r.nuitA); } }
  if (!doc["lumAuto"].isNull()) r.lumAuto = doc["lumAuto"];
  if (!doc["iphone"].isNull()) r.iphone = doc["iphone"];
  if (!doc["wifi"].isNull()) r.wifi = doc["wifi"];
  r.casio = true;   // version lo-fi (22/12) : la montre dort toujours, plus de réglage
  r.lever = false;   // impossible en sommeil profond : seuls les boutons réveillent (toujours allumé : réglage, 22/12)
  return true;
}

size_t reglagesVersJson(char *out, size_t max) {
  const Reglages &r = S.r; JsonDocument doc; char b[8];
  doc["cadran"] = r.cadran; doc["accent"] = r.accent; doc["typo"] = r.typo;
  snprintf(b, sizeof b, "#%06lx", (unsigned long)r.accentPerso); doc["accentPerso"] = b;
  doc["secondes"] = r.secondes; doc["meteoCadran"] = r.meteoCadran; doc["notifCadran"] = r.notifCadran;
  doc["lum"] = r.lum; doc["sons"] = r.sons; doc["vib"] = r.vib; doc["aod"] = r.aod; doc["lever"] = r.lever;
  doc["veille"] = String(r.veille); doc["retourner"] = r.retourner; doc["ndd"] = r.ndd;
  ecrireHeure(b, r.nddDe); doc["nddDe"] = String(b); ecrireHeure(b, r.nddA); doc["nddA"] = String(b);
  doc["eco"] = r.eco; doc["reveilActif"] = r.reveilActif;
  ecrireHeure(b, r.revMin); doc["revH"] = String(b);
  JsonArray j = doc["jours"].to<JsonArray>(); for (int i = 0; i < 7; i++) j.add(r.jours[i]);
  doc["repousser"] = r.repousser; doc["rappel"] = r.rappel;
  ecrireHeure(b, r.rappelMin); doc["rappelH"] = String(b); doc["seuil"] = r.seuil;
  for(auto v:r.minutes) doc["min"].add(v);
  doc["o"] = r.ordre;
  doc["casio"] = r.casio;
  doc["m"] = r.masques;
  { char p[12];
    if (r.nuit) { ecrireHeure(p, r.nuitDe); p[5] = '-'; ecrireHeure(p + 6, r.nuitA); doc["nuit"] = String(p); } else doc["nuit"] = "";
  }
  doc["lumAuto"] = r.lumAuto;
  doc["iphone"] = r.iphone; doc["wifi"] = r.wifi;
  if (measureJson(doc) > 512) {
    for (JsonPair kv : doc.as<JsonObject>()) if (kv.value().is<bool>()) kv.value().set(kv.value().as<bool>() ? 1 : 0);
  }
  return serializeJson(doc, out, max);
}

void reglagesCharger() {
  prefs.begin("lores", true);
  String j = prefs.getString("reglages", "");
  prefs.end();
  if (j.length()) reglagesDepuisJson(j.c_str(), j.length());
  // migrations appliquées une seule fois aux réglages existants (22/12) :
  // version lo-fi (notifications, météo et agenda masqués, sommeil permanent), puis « Casio arty »
  prefs.begin("lores", false);
  bool change = false;
  if (!prefs.getBool("lofi1", false)) {
    S.r.masques |= (1u << 1) | (1u << 2) | (1u << 4); S.r.casio = true;
    prefs.putBool("lofi1", true); change = true;
  }
  if (!prefs.getBool("arty1", false)) {
    strcpy(S.r.cadran, "affiche"); strcpy(S.r.accent, "corail"); strcpy(S.r.typo, "dm"); S.r.aod = false;
    prefs.putBool("arty1", true); change = true;
  }
  if (!prefs.getBool("ciel1", false)) {   // l’écran Ciel (bit 3) visible par défaut, quel que soit l’ancien masque
    S.r.masques &= ~(1u << 3);
    prefs.putBool("ciel1", true); change = true;
  }
  prefs.end();
  if (change) reglagesSauver();
}
void reglagesSauver() {
  char b[700]; size_t n = reglagesVersJson(b, sizeof b);
  prefs.begin("lores", false); prefs.putString("reglages", String(b).substring(0, n)); prefs.end();
}

String secretLire(const char *cle) { prefs.begin("lores", true); String v = prefs.getString(cle, ""); prefs.end(); return v; }
void secretEcrire(const char *cle, const String &v) { prefs.begin("lores", false); prefs.putString(cle, v); prefs.end(); }
