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
// Adresse et en-tête repris de l’intégration Home Assistant danito/hacs-stib-mivb (const.py),
// essayés le 19/12/2026 avec la clé de Laurent : stopsByLine, StopDetails et WaitingTimes répondent.
#define STIB_BASE "https://api-management-opendata-production.azure-api.net/api/datasets/stibmivb"
#define STIB_ENTETE "bmc-partner-key"

static volatile bool relancer = true, tramAChercher = true, villeAChercher = true;
static bool arretCherche[NB_TRAMS];
static float lat = LAT_DEFAUT, lon = LON_DEFAUT;
static char pointStib[NB_TRAMS][16];
static volatile bool meteoVoulue = true, agendaVoulu = true;
void reseauAgendaRelire() { agendaVoulu = true; }

// ---------- réseaux Wi-Fi enregistrés ----------
// Jusqu’à NB_WIFI réseaux, dans l’ordre de l’appli = ordre de préférence (mettre le partage de connexion
// de l’iPhone en dernier). Choix « auto » : le premier de la liste qui est à portée. Sinon, un seul réseau imposé.
static volatile bool listeChangee = true;
static int nbReseaux = 0;
static char nomsReseaux[NB_WIFI][33];
static int8_t choix = -1;   // -1 = auto
static void chargerReseaux() {
  // ancienne version : un seul réseau sous « ssid » / « mdp » → emplacement 0
  String ancien = secretLire("ssid");
  if (ancien.length() && !secretLire("wifi0").length()) { secretEcrire("wifi0", ancien); secretEcrire("wifim0", secretLire("mdp")); secretEcrire("ssid", ""); secretEcrire("mdp", ""); }
  nbReseaux = 0;
  for (int i = 0; i < NB_WIFI; i++) {
    char k[8]; snprintf(k, sizeof k, "wifi%d", i); String ssid = secretLire(k);
    strlcpy(nomsReseaux[i], ssid.c_str(), sizeof nomsReseaux[i]); if (ssid.length()) nbReseaux++;
  }
  String c = secretLire("wifich"); choix = c.length() ? c.toInt() : -1;
  if (choix >= NB_WIFI || (choix >= 0 && !nomsReseaux[choix][0])) choix = -1;
}
const char *reseauNom(int i) { return i >= 0 && i < NB_WIFI ? nomsReseaux[i] : ""; }
int reseauChoix() { return choix; }
void reseauChoisir(int n) {   // -1 = auto ; garde le choix après un redémarrage
  if (n < -1 || n >= NB_WIFI) n = -1;
  char v[4]; snprintf(v, sizeof v, "%d", n); secretEcrire("wifich", v); reseauRelancer();
}
int reseauSuivant() {          // pour le bouton de la montre : AUTO → 1er réseau → 2e… → AUTO
  int n = choix;
  for (int k = 0; k < NB_WIFI; k++) { n++; if (n >= NB_WIFI) return -1; if (nomsReseaux[n][0]) return n; }
  return -1;
}
int reseauActuel() {           // emplacement du réseau relié, -1 sinon
  if (WiFi.status() != WL_CONNECTED) return -1;
  String s = WiFi.SSID(); for (int i = 0; i < NB_WIFI; i++) if (nomsReseaux[i][0] && s == nomsReseaux[i]) return i;
  return -1;
}
static bool essayer(int i) {
  char k[8]; snprintf(k, sizeof k, "wifim%d", i); String mdp = secretLire(k);
  WiFi.begin(nomsReseaux[i], mdp.length() ? mdp.c_str() : nullptr);
  for (int t = 0; t < 24 && WiFi.status() != WL_CONNECTED; t++) vTaskDelay(pdMS_TO_TICKS(500));
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.disconnect(); return false;
}
static bool relier() {
  if (choix >= 0) return essayer(choix);
  // un seul balayage, puis on prend le premier réseau de la liste qui est visible
  int n = WiFi.scanNetworks(false, false, false, 120);
  bool vu[NB_WIFI] = {};
  for (int j = 0; j < n; j++) { String s = WiFi.SSID(j); for (int i = 0; i < NB_WIFI; i++) if (nomsReseaux[i][0] && s == nomsReseaux[i]) vu[i] = true; }
  WiFi.scanDelete();
  for (int i = 0; i < NB_WIFI; i++) if (vu[i] && essayer(i)) return true;
  return false;
}
void reseauRelancer() { listeChangee = true; relancer = true; }
void reseauTramOublier() { tramAChercher = true; }   // l’arrêt déjà trouvé reste en mémoire (clé « stibptN »)
void reseauMeteoOublierVille() { villeAChercher = true; meteoVoulue = true; }
void meteoDemander() { meteoVoulue = true; }

// GET en HTTPS. Les certificats ne sont pas vérifiés pour l’instant (voir README, « À faire »).
static bool lireJson(const String &url, JsonDocument &doc, const char *cle = nullptr, JsonDocument *filtre = nullptr) {
  NetworkClientSecure client; client.setInsecure();
  HTTPClient http; http.useHTTP10(true); // getStream ne décode pas les réponses chunked
  http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
  if (cle) http.addHeader(STIB_ENTETE, cle);
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    DeserializationError e = filtre ? deserializeJson(doc, http.getStream(), DeserializationOption::Filter(*filtre)) : deserializeJson(doc, http.getStream());
    ok = !e;
    if (e) Serial.printf("Erreur JSON : %s\n", e.c_str());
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
  if (!lireJson(url, doc) || doc["current"]["temperature_2m"].isNull()) {
    S.meteo.erreur = true; return;
  }
  Meteo m = S.meteo;
  m.erreur = false;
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
static void chercherArret(int i, const String &cle) {   // retrouve l’identifiant STIB de l’arrêt i
  const ArretTram &r = S.arrets[i]; Tram &T = S.trams[i];
  arretCherche[i] = true; pointStib[i][0] = 0;
  char k[10]; snprintf(k, sizeof k, "stibpt%d", i);
  String memo = secretLire(k), id = String(r.arret) + "|" + r.ligne + "|" + r.sens;
  if (memo.startsWith(id + "=")) {
    String v = memo.substring(id.length() + 1); int p = v.indexOf('|');
    strncpy(pointStib[i], v.substring(0, p < 0 ? v.length() : p).c_str(), sizeof pointStib[i] - 1);
    if (p >= 0) strncpy(T.destination, v.substring(p + 1).c_str(), sizeof T.destination - 1);
    return;
  }
  JsonDocument doc;
  if (!lireJson(String(STIB_BASE "/static/stopsByLine?where=lineid%3D") + encoder(r.ligne), doc, cle.c_str())) { strcpy(T.etat, "STIB INJOIGNABLE (CLÉ ?)"); return; }
  String sens = simplifier(r.sens), arret = simplifier(r.arret);
  for (JsonVariantConst ligne : doc["results"].as<JsonArrayConst>()) {
    JsonDocument t1, t2;
    JsonVariantConst dest = champ(ligne["destination"], t1);
    String fr = simplifier(dest["fr"] | "");
    if (sens.length() && fr.indexOf(sens) < 0) continue;
    const char *d = dest["fr"] | "";
    for (JsonVariantConst pt : champ(ligne["points"], t2).as<JsonArrayConst>()) {
      String pid = pt["id"].is<const char *>() ? String(pt["id"].as<const char *>()) : String(pt["id"].as<long>());
      JsonDocument det;
      if (!lireJson(String(STIB_BASE "/static/StopDetails?where=id%3D") + pid, det, cle.c_str())) continue;
      JsonDocument t3; JsonVariantConst nom = champ(det["results"][0]["name"], t3);
      if (simplifier(nom["fr"] | "").indexOf(arret) >= 0 || simplifier(nom["nl"] | "").indexOf(arret) >= 0) {
        // StopDetails dit « 3508F », WaitingTimes attend « 3508 » (vérifié le 19/12/2026 avec la clé de Laurent)
        while (pid.length() && isalpha((unsigned char)pid[pid.length() - 1])) pid.remove(pid.length() - 1);
        strncpy(pointStib[i], pid.c_str(), sizeof pointStib[i] - 1);
        strncpy(T.destination, d, sizeof T.destination - 1);
        secretEcrire(k, id + "=" + pid + "|" + d);
        return;
      }
    }
  }
  strcpy(T.etat, "ARRÊT INTROUVABLE SUR CETTE LIGNE");
}
static time_t lireIso(const char *s) {   // 2026-12-18T17:42:00+01:00
  struct tm t = {}; int oh = 0, om = 0; char signe = '+';
  if (sscanf(s, "%d-%d-%dT%d:%d:%d%c%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &signe, &oh, &om) < 6) return 0;
  t.tm_year -= 1900; t.tm_mon -= 1;
  setenv("TZ", "UTC0", 1); tzset(); time_t q = mktime(&t); setenv("TZ", FUSEAU_BRUXELLES, 1); tzset();
  return q - (signe == '-' ? -1 : 1) * (oh * 3600 + om * 60);
}
static void chargerTram(int i, const String &cle) {
  JsonDocument doc;
  if (!lireJson(String(STIB_BASE "/rt/WaitingTimes?where=pointid%3D") + pointStib[i], doc, cle.c_str())) { strcpy(S.trams[i].etat, "STIB INJOIGNABLE"); return; }
  Tram t = S.trams[i]; int n = 0; time_t now = time(nullptr);
  for (JsonVariantConst row : doc["results"].as<JsonArrayConst>()) {
    String lid = row["lineid"].is<const char *>() ? String(row["lineid"].as<const char *>()) : String(row["lineid"].as<long>());
    if (lid != S.arrets[i].ligne) continue;
    JsonDocument tmp;
    for (JsonVariantConst p : champ(row["passingtimes"], tmp).as<JsonArrayConst>()) {
      time_t q = lireIso(p["expectedArrivalTime"] | "");
      if (q && n < 3) t.minutes[n++] = q > now ? (q - now) / 60 : 0;
    }
  }
  for (int i = n; i < 3; i++) t.minutes[i] = -1;
  t.valide = n > 0; t.maj = now; if (!n) strcpy(t.etat, "AUCUN PASSAGE ANNONCÉ");
  S.trams[i] = t;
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
    // Wi-Fi coupé : réglage, ou heures de nuit (rien à aller chercher pendant qu’on dort)
    if (!S.r.wifi || nuitActive()) { if (WiFi.getMode() != WIFI_OFF) WiFi.mode(WIFI_OFF); S.wifiRelie = false; relancer = true; continue; }
    if (listeChangee) { listeChangee = false; chargerReseaux(); }
    if (!nbReseaux) { S.wifiRelie = false; continue; }
    // Hors de portée de tous les réseaux : nouvel essai de plus en plus espacé (1, 2, 5, 10 puis 30 min),
    // car chaque essai balaie les canaux et coûte de la batterie.
    static const uint32_t ATTENTE[] = {60000, 120000, 300000, 600000, 1800000}; static uint8_t echecs = 0;
    if (relancer || (WiFi.status() != WL_CONNECTED && millis() - essaiWifi > ATTENTE[echecs])) {
      if (relancer) echecs = 0;
      relancer = false; essaiWifi = millis();
      WiFi.mode(WIFI_STA); WiFi.setSleep(true);
      WiFi.disconnect();
      if (relier()) {
        echecs = 0;
        configTzTime(FUSEAU_BRUXELLES, "pool.ntp.org", "time.google.com");
        struct tm t; if (getLocalTime(&t, 10000)) heureRegler(time(nullptr));
      } else { if (echecs < 4) echecs++; WiFi.mode(WIFI_OFF); }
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
      static uint32_t essaiArrets = 0;   // arrêt pas trouvé (STIB injoignable, nom mal écrit) : nouvel essai toutes les 30 min
      if (essaiArrets && millis() - essaiArrets > 30 * 60000UL) for (int i = 0; i < S.nbArrets; i++) if (!pointStib[i][0]) { tramAChercher = true; break; }
      if (tramAChercher) { essaiArrets = millis(); tramAChercher = false; for (int i = 0; i < NB_TRAMS; i++) arretCherche[i] = false; dernierTram = 0; }
      // Tram à la demande : seulement écran Tram ouvert, et seulement aux heures choisies dans l’appli
      bool ouvert = S.ecran == E_TRAM && !enVeille(millis());
      if (ouvert && (tramHeure() || (S.tramManuel && S.tramVoulu))) {
        for (int i = 0; i < S.nbArrets; i++) if (!arretCherche[i] || (S.tramManuel && S.tramVoulu && !pointStib[i][0])) chercherArret(i, cle);
        if (S.tramVoulu || !dernierTram || millis() - dernierTram > 60000) {
          S.tramVoulu = false;
          for (int i = 0; i < S.nbArrets; i++) if (pointStib[i][0]) chargerTram(i, cle);
          dernierTram = millis();
        }
      }
    } else if (!cle.length()) for (int i = 0; i < NB_TRAMS; i++) strcpy(S.trams[i].etat, "CLÉ STIB À ENVOYER DEPUIS L’APPLI");
  }
}

void reseauDemarrer() {
  xTaskCreatePinnedToCore(tache, "reseau", 12288, nullptr, 1, nullptr, 0);
}
