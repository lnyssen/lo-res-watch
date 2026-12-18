#include "reseau.h"
#include "config.h"
#include "etat.h"
#include "ecrans.h"
#include "reglages.h"
#include "materiel.h"
#include "ical.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <ArduinoJson.h>

// API STIB sur le portail Belgian Mobility (compte gratuit + clé).
// Adresse et en-tête repris de l’intégration Home Assistant danito/hacs-stib-mivb (const.py) :
// à confirmer avec la vraie clé de Laurent.
#define STIB_BASE "https://api-management-opendata-production.azure-api.net/api/datasets/stibmivb"
#define STIB_ENTETE "bmc-partner-key"

static volatile bool relancer = true, tramAChercher = true, villeAChercher = true;
static float lat = LAT_DEFAUT, lon = LON_DEFAUT;
static char pointStib[16] = "";
static volatile bool meteoVoulue = true, agendaVoulu = true;
void reseauAgendaRelire() { agendaVoulu = true; }

void reseauRelancer() { relancer = true; }
void reseauTramOublier() { tramAChercher = true; pointStib[0] = 0; secretEcrire("stibpt", ""); }
void reseauMeteoOublierVille() { villeAChercher = true; meteoVoulue = true; }
void meteoDemander() { meteoVoulue = true; }

// GET en HTTPS. Les certificats ne sont pas vérifiés pour l’instant (voir README, « À faire »).
static bool lireJson(const String &url, JsonDocument &doc, const char *cle = nullptr, JsonDocument *filtre = nullptr) {
  NetworkClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
  if (cle) http.addHeader(STIB_ENTETE, cle);
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    DeserializationError e = filtre ? deserializeJson(doc, http.getStream(), DeserializationOption::Filter(*filtre)) : deserializeJson(doc, http.getStream());
    ok = !e;
  }
  Serial.printf("GET %s -> %d\n", url.substring(0, 80).c_str(), code);
  http.end();
  return ok;
}
static String encoder(const char *s) {
  String o; char b[4];
  for (; *s; s++) { uint8_t c = *s; if (isalnum(c) || c == '-' || c == '_' || c == '.') o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; } }
  return o;
}
// majuscules ASCII et lettres accentuées courantes ramenées à leur base, pour comparer des noms d’arrêts
static String simplifier(const char *s) {
  String o; const char *p = s;
  while (*p) {
    uint8_t c = *p;
    if (c == 0xC3 && p[1]) { uint8_t d = p[1] | 0x20; p += 2;
      o += (d >= 0xA0 && d <= 0xA5) ? 'A' : (d == 0xA7) ? 'C' : (d >= 0xA8 && d <= 0xAB) ? 'E' : (d >= 0xAC && d <= 0xAF) ? 'I' : (d >= 0xB2 && d <= 0xB6) ? 'O' : (d >= 0xB9 && d <= 0xBC) ? 'U' : '?'; continue; }
    if (isalnum(c)) o += (char)toupper(c);
    p++;
  }
  return o;
}

// ---------- météo ----------
static void chercherVille() {
  String v = secretLire("ville");
  if (!v.length()) { villeAChercher = false; return; }
  JsonDocument doc;
  if (lireJson("https://geocoding-api.open-meteo.com/v1/search?count=1&language=fr&name=" + encoder(v.c_str()), doc)) {
    JsonVariantConst r = doc["results"][0];
    if (!r.isNull()) { lat = r["latitude"]; lon = r["longitude"]; String n = r["name"] | v; n.toUpperCase(); strncpy(S.meteo.ville, n.c_str(), sizeof S.meteo.ville - 1); }
    villeAChercher = false;
  }
}
static void chargerMeteo() {
  char url[400];
  snprintf(url, sizeof url, "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
           "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,wind_direction_10m"
           "&hourly=temperature_2m,precipitation&daily=temperature_2m_max,temperature_2m_min"
           "&forecast_hours=12&forecast_days=1&timezone=Europe%%2FBrussels", lat, lon);
  JsonDocument doc;
  if (!lireJson(url, doc)) return;
  Meteo m = S.meteo;
  JsonVariantConst c = doc["current"];
  m.temp = lroundf(c["temperature_2m"].as<float>()); m.ressenti = lroundf(c["apparent_temperature"].as<float>());
  m.code = c["weather_code"]; m.vent = lroundf(c["wind_speed_10m"].as<float>()); m.dirVent = c["wind_direction_10m"];
  m.tmax = lroundf(doc["daily"]["temperature_2m_max"][0].as<float>()); m.tmin = lroundf(doc["daily"]["temperature_2m_min"][0].as<float>());
  for (int i = 0; i < 12; i++) { m.pluie[i] = doc["hourly"]["precipitation"][i] | 0.0f; m.tempH[i] = lroundf(doc["hourly"]["temperature_2m"][i] | 0.0f); }
  m.valide = true; m.exemple = false; m.maj = time(nullptr);
  S.meteo = m;
}

// ---------- tram STIB ----------
static JsonVariantConst champ(JsonVariantConst v, JsonDocument &tmp) {   // certains champs sont du JSON dans une chaîne
  if (v.is<const char *>()) { if (!deserializeJson(tmp, v.as<const char *>())) return tmp.as<JsonVariantConst>(); }
  return v;
}
static void chercherArret(const String &cle) {
  const Reglages &r = S.r;
  if (!r.tramArret[0] || !r.tramLigne[0]) { strcpy(S.tram.etat, "ARRÊT OU LIGNE À RÉGLER"); tramAChercher = false; return; }
  String memo = secretLire("stibpt"), id = String(r.tramArret) + "|" + r.tramLigne + "|" + r.tramSens;
  if (memo.startsWith(id + "=")) { strncpy(pointStib, memo.substring(id.length() + 1).c_str(), sizeof pointStib - 1); tramAChercher = false; return; }
  JsonDocument doc;
  if (!lireJson(String(STIB_BASE "/static/stopsByLine?where=lineid%3D") + encoder(r.tramLigne), doc, cle.c_str())) { strcpy(S.tram.etat, "STIB INJOIGNABLE (CLÉ ?)"); return; }
  String sens = simplifier(r.tramSens), arret = simplifier(r.tramArret);
  for (JsonVariantConst ligne : doc["results"].as<JsonArrayConst>()) {
    JsonDocument t1, t2;
    JsonVariantConst dest = champ(ligne["destination"], t1);
    String fr = simplifier(dest["fr"] | "");
    if (sens.length() && fr.indexOf(sens) < 0) continue;
    const char *d = dest["fr"] | ""; strncpy(S.tram.destination, d, sizeof S.tram.destination - 1);
    for (JsonVariantConst pt : champ(ligne["points"], t2).as<JsonArrayConst>()) {
      String pid = pt["id"].is<const char *>() ? String(pt["id"].as<const char *>()) : String(pt["id"].as<long>());
      JsonDocument det;
      if (!lireJson(String(STIB_BASE "/static/StopDetails?where=id%3D") + pid, det, cle.c_str())) continue;
      JsonDocument t3; JsonVariantConst nom = champ(det["results"][0]["name"], t3);
      if (simplifier(nom["fr"] | "").indexOf(arret) >= 0 || simplifier(nom["nl"] | "").indexOf(arret) >= 0) {
        strncpy(pointStib, pid.c_str(), sizeof pointStib - 1);
        secretEcrire("stibpt", id + "=" + pid);
        tramAChercher = false; return;
      }
    }
  }
  strcpy(S.tram.etat, "ARRÊT INTROUVABLE SUR CETTE LIGNE"); tramAChercher = false;
}
static time_t lireIso(const char *s) {   // 2026-12-18T17:42:00+01:00
  struct tm t = {}; int oh = 0, om = 0; char signe = '+';
  if (sscanf(s, "%d-%d-%dT%d:%d:%d%c%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &signe, &oh, &om) < 6) return 0;
  t.tm_year -= 1900; t.tm_mon -= 1;
  setenv("TZ", "UTC0", 1); tzset(); time_t q = mktime(&t); setenv("TZ", FUSEAU_BRUXELLES, 1); tzset();
  return q - (signe == '-' ? -1 : 1) * (oh * 3600 + om * 60);
}
static void chargerTram(const String &cle) {
  JsonDocument doc;
  if (!lireJson(String(STIB_BASE "/rt/WaitingTimes?where=pointid%3D") + pointStib, doc, cle.c_str())) { strcpy(S.tram.etat, "STIB INJOIGNABLE"); return; }
  Tram t = S.tram; int n = 0; time_t now = time(nullptr);
  for (JsonVariantConst row : doc["results"].as<JsonArrayConst>()) {
    String lid = row["lineid"].is<const char *>() ? String(row["lineid"].as<const char *>()) : String(row["lineid"].as<long>());
    if (lid != S.r.tramLigne) continue;
    JsonDocument tmp;
    for (JsonVariantConst p : champ(row["passingtimes"], tmp).as<JsonArrayConst>()) {
      time_t q = lireIso(p["expectedArrivalTime"] | "");
      if (q && n < 3) t.minutes[n++] = q > now ? (q - now) / 60 : 0;
    }
  }
  for (int i = n; i < 3; i++) t.minutes[i] = -1;
  t.valide = n > 0; t.maj = now; if (!n) strcpy(t.etat, "AUCUN PASSAGE ANNONCÉ");
  S.tram = t;
}

// ---------- agendas iCal (Google, Outlook) ----------
// Le fichier est lu ligne par ligne au fil du téléchargement : un agenda de plusieurs Mo passe.
static LecteurIcal lecteur;
static void chargerAgendas() {
  lecteur.commencer(time(nullptr));
  int lus = 0, ok = 0;
  for (int i = 0; i < 8; i++) {
    char k[8]; snprintf(k, sizeof k, "ical%d", i); String url = secretLire(k);
    if (!url.length()) continue;
    snprintf(k, sizeof k, "icaln%d", i); lecteur.source(secretLire(k).c_str()); lus++;
    NetworkClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(15000); http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(client, url)) continue;
    int code = http.GET();
    Serial.printf("agenda %d -> %d\n", i, code);
    if (code == 200) {
      NetworkClient *flux = http.getStreamPtr(); char ligne[600]; uint32_t debut = millis();
      int reste = http.getSize();   // -1 si inconnu (envoi par morceaux)
      while (http.connected() && (reste > 0 || reste == -1) && millis() - debut < 60000) {
        if (!flux->available()) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        size_t n = flux->readBytesUntil('\n', ligne, sizeof ligne - 1); ligne[n] = 0;
        if (reste > 0) reste -= n + 1;
        lecteur.ligneBrute(ligne);
      }
      lecteur.terminer(); ok++;
    }
    http.end();
  }
  RendezVous r[NB_RDV]; int n = lecteur.resultat(r, NB_RDV);
  for (int i = 0; i < n; i++) S.rdv[i] = r[i];
  S.nbRdv = n; S.agendaRelie = lus > 0 && ok > 0; if (ok) S.agendaMaj = time(nullptr);
}

// ---------- tâche réseau ----------
static void tache(void *) {
  uint32_t derniereMeteo = 0, dernierTram = 0, essaiWifi = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (!S.r.wifi) { if (WiFi.getMode() != WIFI_OFF) WiFi.mode(WIFI_OFF); S.wifiRelie = false; continue; }
    String ssid = secretLire("ssid");
    if (!ssid.length()) { S.wifiRelie = false; continue; }
    if (relancer || (WiFi.status() != WL_CONNECTED && millis() - essaiWifi > 60000)) {
      relancer = false; essaiWifi = millis();
      WiFi.mode(WIFI_STA); WiFi.setSleep(true); WiFi.begin(ssid.c_str(), secretLire("mdp").c_str());
      for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) vTaskDelay(pdMS_TO_TICKS(500));
      if (WiFi.status() == WL_CONNECTED) {
        configTzTime(FUSEAU_BRUXELLES, "pool.ntp.org", "time.google.com");
        struct tm t; if (getLocalTime(&t, 10000)) heureRegler(time(nullptr));
      }
    }
    S.wifiRelie = WiFi.status() == WL_CONNECTED;
    if (!S.wifiRelie) continue;
    uint32_t freq = economie() ? 120 : (uint32_t)secretLire("freq").toInt(); if (freq < 10) freq = 30;
    if (villeAChercher) chercherVille();
    if (meteoVoulue || millis() - derniereMeteo > freq * 60000UL || !derniereMeteo) { meteoVoulue = false; chargerMeteo(); derniereMeteo = millis(); }
    static uint32_t dernierAgenda = 0; static int jourAgenda = -1;
    { struct tm t; time_t q = time(nullptr); localtime_r(&q, &t);
      uint32_t periode = (economie() ? 60 : 15) * 60000UL;
      if (S.heureValide && (agendaVoulu || !dernierAgenda || millis() - dernierAgenda > periode || t.tm_yday != jourAgenda)) {
        agendaVoulu = false; jourAgenda = t.tm_yday; chargerAgendas(); dernierAgenda = millis();
      } }
    String cle = secretLire("stib");
    if (S.r.tramActif && cle.length() && !economie()) {
      if (tramAChercher) chercherArret(cle);
      // toutes les minutes, seulement quand l’écran Tram est ouvert ou que la montre est allumée
      if (pointStib[0] && millis() - dernierTram > 60000 && !enVeille(millis())) { chargerTram(cle); dernierTram = millis(); }
    } else if (!cle.length()) strcpy(S.tram.etat, "CLÉ STIB À ENVOYER DEPUIS L’APPLI");
  }
}

void reseauDemarrer() {
  String memo = secretLire("stibpt"); (void)memo;
  xTaskCreatePinnedToCore(tache, "reseau", 12288, nullptr, 1, nullptr, 0);
}
