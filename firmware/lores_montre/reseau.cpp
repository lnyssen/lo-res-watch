#include "reseau.h"
#include "horaires.h"
#include "config.h"
#include "etat.h"
#include "ecrans.h"
#include "reglages.h"
#include "materiel.h"
#include "ical.h"
#include <WiFi.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <ArduinoJson.h>

static volatile bool relancer = true, villeAChercher = true;
static float lat = LAT_DEFAUT, lon = LON_DEFAUT;
static volatile bool meteoVoulue = true, agendaVoulu = true;
struct AgendaLocal { time_t maj; uint8_t nb; RendezVous rdv[NB_RDV]; };
static AgendaLocal local{};
static void stocker(const char *cle,const void *ptr,size_t taille){
  Preferences cache;
  if(cache.begin("lores-cache",false)){
    if(taille) cache.putBytes(cle,ptr,taille); else cache.remove(cle);
    cache.end();
  }
}
static bool memeJour(time_t date){
  time_t now=time(nullptr); tm a={},b={}; localtime_r(&date,&a); localtime_r(&now,&b);
  return a.tm_year==b.tm_year && a.tm_yday==b.tm_yday;
}
static void restaurer(){
  Preferences cache;
  if(!cache.begin("lores-cache",true)) return;
  if(cache.getBytesLength("met14")==sizeof(Meteo)) cache.getBytes("met14",&S.meteo,sizeof(Meteo));
  if(cache.getBytesLength("ag14")==sizeof(local) && cache.getBytes("ag14",&local,sizeof(local))==sizeof(local)
      && S.heureValide && memeJour(local.maj) && local.nb<=NB_RDV){
    memcpy(S.rdv,local.rdv,sizeof S.rdv); S.nbRdv=local.nb; S.agendaMaj=local.maj; S.agendaRelie=true;
  }
  cache.end();
}
void reseauAgendaRelire() { stocker("ag14",nullptr,0); S.nbRdv=0; S.agendaRelie=false; agendaVoulu=true; }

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
// Connexion rapide : on garde le canal et l’adresse (BSSID) du dernier point d’accès réussi pour chaque réseau,
// ce qui évite le balayage de tous les canaux (diagnostic du 22/12). En cas d’échec, connexion normale.
static bool attendre(int dixiemes) {
  for (int t = 0; t < dixiemes && WiFi.status() != WL_CONNECTED; t++) vTaskDelay(pdMS_TO_TICKS(100));
  return WiFi.status() == WL_CONNECTED;
}
static bool essayer(int i) {
  char k[8]; snprintf(k, sizeof k, "wifim%d", i); String mdp = secretLire(k);
  const char *m = mdp.length() ? mdp.c_str() : nullptr;
  char ck[8]; snprintf(ck, sizeof ck, "wfc%d", i);
  uint8_t cache[7] = {};
  { Preferences p; if (p.begin("lores-cache", true)) { p.getBytes(ck, cache, sizeof cache); p.end(); } }
  if (cache[0] >= 1 && cache[0] <= 14) {
    WiFi.begin(nomsReseaux[i], m, cache[0], cache + 1);
    if (attendre(60)) { Serial.println("Wi-Fi : connexion rapide"); return true; }
    WiFi.disconnect(); vTaskDelay(pdMS_TO_TICKS(100));
  }
  WiFi.begin(nomsReseaux[i], m);
  if (attendre(120)) {
    cache[0] = WiFi.channel(); memcpy(cache + 1, WiFi.BSSID(), 6); stocker(ck, cache, sizeof cache);
    return true;
  }
  WiFi.disconnect(); return false;
}
static bool relier() {
  if (choix >= 0) return essayer(choix);
  static int precedent=-2;
  if(precedent==-2) precedent=secretLire("dernierwifi").toInt()-1;
  if(precedent>=0 && precedent<NB_WIFI && nomsReseaux[precedent][0] && essayer(precedent)) return true;
  int n=WiFi.scanNetworks(false,false,false,180);
  bool vu[NB_WIFI]={};
  for(int j=0;j<n;j++) for(int i=0;i<NB_WIFI;i++)
    if(nomsReseaux[i][0] && WiFi.SSID(j)==nomsReseaux[i]) vu[i]=true;
  WiFi.scanDelete();
  for(int i=0;i<NB_WIFI;i++) if(vu[i] && i!=precedent && essayer(i)){
    precedent=i; secretEcrire("dernierwifi",String(i+1)); return true;
  }
  return false;
}
void reseauRelancer() { listeChangee = true; relancer = true; }
void reseauMeteoOublierVille() { villeAChercher = true; meteoVoulue = true; }
void meteoDemander() { if(S.wifiEchec) relancer=true; meteoVoulue = true; }

// GET en HTTPS. Les certificats ne sont pas vérifiés pour l’instant (voir README, « À faire »).
static bool lireJson(const String &url, JsonDocument &doc, JsonDocument *filtre = nullptr) {
  NetworkClientSecure client; client.setInsecure();
  HTTPClient http; http.useHTTP10(true); // getStream ne décode pas les réponses chunked
  http.setTimeout(10000);
  if (!http.begin(client, url)) return false;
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
           "&forecast_hours=30&forecast_days=1&timezone=Europe%%2FBrussels", lat, lon);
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
  for (int i = 0; i < 30; i++) { m.pluie[i] = doc["hourly"]["precipitation"][i] | 0.0f; m.tempH[i] = lroundf(doc["hourly"]["temperature_2m"][i] | 0.0f); }
  m.valide = true; m.exemple = false; m.maj = time(nullptr);
  Serial.println("Meteo valide");
  S.meteo = m; stocker("met14",&m,sizeof m);
}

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
    HTTPClient http; http.useHTTP10(true); http.setTimeout(15000); http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(client, url)) continue;
    int code = http.GET();
    Serial.printf("agenda %d -> %d\n", i, code);
    if (code == 200) {
      NetworkClient *flux = http.getStreamPtr();
      static char ligne[600];
      static uint8_t bloc[2048];
      uint32_t debut = millis(), activite = debut, pause = debut;
      int reste = http.getSize();
      size_t n = 0;
      bool fin = false;
      while (!fin && reste != 0 && millis()-debut<60000 && millis()-activite<6000) {
        int dispo=flux->available();
        if (dispo<=0) {
          if (!http.connected()) break;
          vTaskDelay(pdMS_TO_TICKS(10)); continue;
        }
        int lu=flux->read(bloc, min(dispo,(int)sizeof bloc));
        if (lu<=0) { vTaskDelay(1); continue; }
        activite=millis();
        if (reste>0) reste-=lu;
        for(int k=0;k<lu;k++) {
          if(bloc[k]=='\n') {
            ligne[n]=0; n=0;
            lecteur.ligneBrute(ligne);
            if(!strncmp(ligne,"END:VCALENDAR",13)) { fin=true; break; }
          } else if(n<sizeof ligne-1) ligne[n++]=bloc[k];
        }
        if (millis()-pause>=40) { vTaskDelay(1); pause=millis(); }
      }
      if(n) { ligne[n]=0; lecteur.ligneBrute(ligne); }
      Serial.printf("agenda fin %d en %lu ms, pile %u\n",i,(unsigned long)(millis()-debut),uxTaskGetStackHighWaterMark(nullptr));
      lecteur.terminer(); if(fin || reste==0) ok++;
    }
    http.end();
  }
  if(lus && !ok) return;
  static RendezVous r[NB_RDV]; int n = lecteur.resultat(r, NB_RDV);
  for (int i = 0; i < n; i++) S.rdv[i] = r[i];
  S.nbRdv = n; S.agendaRelie = lus > 0 && ok > 0; if(ok) {
    S.agendaMaj=time(nullptr);
    local={}; local.maj=S.agendaMaj; local.nb=n;
    memcpy(local.rdv,S.rdv,n*sizeof(RendezVous));
    if(!agendaVoulu) stocker("ag14",&local,sizeof local);
  }
}

// ---------- tâche réseau ----------
static void tache(void *) {
  int dernierCreneau = -1;
  bool ntpInitialise = false;
  uint32_t essaiWifi = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    // Wi-Fi coupé : réglage, ou heures de nuit (rien à aller chercher pendant qu’on dort)
    if (!S.r.wifi || nuitActive()) { if (WiFi.getMode() != WIFI_OFF) WiFi.mode(WIFI_OFF); S.wifiRelie = false; relancer = true; continue; }
    if (listeChangee) { listeChangee = false; chargerReseaux(); }
    if (!nbReseaux) { S.wifiRelie = false; S.wifiEchec=true; continue; }
    static uint32_t derniereActivite=0;
    static const uint32_t attente[]={60000,120000,300000,600000,1800000};
    static uint8_t echecs=0;
    uint32_t t=millis();
    time_t instant=time(nullptr);
    struct tm locale={}; localtime_r(&instant,&locale);
    bool programme=S.heureValide && creneauMeteo(locale)>dernierCreneau;
    bool meteo=meteoVoulue || programme;
    bool agenda=agendaVoulu || programme;
    if (!relancer && !meteo && !agenda) {
      if (WiFi.getMode()!=WIFI_OFF && t-derniereActivite>8000) {
        WiFi.disconnect(false,false); vTaskDelay(pdMS_TO_TICKS(150)); WiFi.mode(WIFI_OFF); S.wifiRelie=false; Serial.println("WiFi repos");
      }
      continue;
    }
    if (relancer) echecs=0;
    if (echecs && t-essaiWifi<attente[echecs-1]) continue;
    if (relancer || WiFi.status()!=WL_CONNECTED) {
      relancer=false; essaiWifi=t;
      WiFi.mode(WIFI_STA); WiFi.setSleep(true);
      WiFi.disconnect();
      if (relier()) {
        echecs = 0;
        if (!S.heureValide || !ntpInitialise) {
          ntpInitialise=true;
          configTzTime(FUSEAU_BRUXELLES, "pool.ntp.org", "time.google.com");
          struct tm heure; if (getLocalTime(&heure, 5000)) heureRegler(time(nullptr));
        }
      } else {
        if(echecs<5) echecs++;
        WiFi.mode(WIFI_OFF); S.wifiRelie=false; S.wifiEchec=true; continue;
      }
    }
    S.wifiRelie=true; S.wifiEchec=false;
    if (meteo) {
      meteoVoulue=false;
      if (villeAChercher) chercherVille();
      chargerMeteo();
      instant=time(nullptr); localtime_r(&instant,&locale);
      if (S.heureValide) dernierCreneau=creneauMeteo(locale);
    }
    if (agenda) {
      agendaVoulu=false;
      if(S.heureValide) chargerAgendas();

    }
    derniereActivite=millis();
  }
}

void reseauDemarrer() {
  restaurer();
  xTaskCreatePinnedToCore(tache, "reseau", 16384, nullptr, 1, nullptr, 0);
}
