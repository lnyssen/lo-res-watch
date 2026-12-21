#include "ble.h"
#include "config.h"
#include "etat.h"
#include "ecrans.h"
#include "reglages.h"
#include "reseau.h"
#include "materiel.h"
#include <NimBLEDevice.h>
#include <ArduinoJson.h>

// ---------- UUID ----------
// Service Lo-Res : compagnon/PROTOCOLE.md
#define UUID_LORES "9e1bab22-832b-4165-b176-a4951e955fcd"
#define UUID_REGLAGES "bf46b159-deb2-4730-88ae-6d73b72f8374"
#define UUID_ETAT "4a215933-d78a-4874-bb04-81dd7dbbe64b"
#define UUID_COMMANDE "ddcae8ec-9d02-4263-a91b-2236eda968b8"
#define UUID_APPLIS "b8fda103-24bd-4de1-b166-e869a154bf43"
// Apple Notification Center Service et Apple Media Service (spécifications Apple)
static const NimBLEUUID ANCS("7905F431-B5CE-4E99-A40F-4B1E122D00D0");
static const NimBLEUUID ANCS_SOURCE("9FBF120D-6301-42D9-8C58-25E699A21DBD");
static const NimBLEUUID ANCS_CONTROLE("69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9");
static const NimBLEUUID ANCS_DONNEES("22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB");
static const NimBLEUUID AMS("89D3502B-0F36-433A-8EF4-C502AD55F8DC");
static const NimBLEUUID AMS_COMMANDE("9B3C81D8-57B1-4A8A-B8DF-0E56F7CA51C2");
static const NimBLEUUID AMS_MAJ("2F7CABCE-808D-411F-9A0C-BB92BA96C102");
static const NimBLEUUID CTS((uint16_t)0x1805), CTS_HEURE((uint16_t)0x2A2B);

static NimBLEServer *serveur;
static NimBLECharacteristic *cReglages, *cEtat, *cApplis;
static NimBLEClient *iphone = nullptr;
static uint16_t iphoneHandle = BLE_HS_CONN_HANDLE_NONE;
static NimBLERemoteCharacteristic *ancsControle = nullptr, *amsCommandeCar = nullptr;

// ---------- file d’attente : tout ce qui arrive est traité dans loop() ----------
enum TypeMsg : uint8_t { M_CONNEXION, M_AUTH, M_DECONNEXION, M_REGLAGES, M_COMMANDE, M_APPLIS, M_ANCS_SOURCE, M_ANCS_DONNEES, M_AMS };
struct Msg { TypeMsg type; uint16_t handle; uint16_t n; uint8_t data[512]; };
static QueueHandle_t file;
static void poster(TypeMsg t, uint16_t h, const uint8_t *d = nullptr, size_t n = 0) {
  static Msg m;   // utilisé seulement depuis la tâche Bluetooth
  m.type = t; m.handle = h; m.n = n > sizeof m.data ? sizeof m.data : n; if (d) memcpy(m.data, d, m.n);
  xQueueSend(file, &m, 0);
}

// ---------- serveur ----------
class RappelsServeur : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, NimBLEConnInfo &c) override { poster(M_CONNEXION, c.getConnHandle()); NimBLEDevice::startAdvertising(); }
  void onDisconnect(NimBLEServer *s, NimBLEConnInfo &c, int) override { poster(M_DECONNEXION, c.getConnHandle()); }
  void onAuthenticationComplete(NimBLEConnInfo &c) override { if (c.isEncrypted()) poster(M_AUTH, c.getConnHandle()); }
};
class RappelsEcriture : public NimBLECharacteristicCallbacks {
  TypeMsg type;
 public:
  RappelsEcriture(TypeMsg t) : type(t) {}
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &i) override { NimBLEAttValue v = c->getValue(); poster(type, i.getConnHandle(), v.data(), v.length()); }
};

static void majEtat(bool notifier) {
  char b[96]; snprintf(b, sizeof b, "{\"batt\":%d,\"charge\":%s,\"iphone\":%s,\"version\":\"%s\"}", S.batt, S.charge ? "true" : "false", S.iphoneRelie ? "true" : "false", LORES_VERSION);
  cEtat->setValue((uint8_t *)b, strlen(b)); if (notifier) cEtat->notify();
}
void bleEtatChange() { if (cEtat) majEtat(true); }
void bleReglagesChanges() {
  static char b[700]; size_t n = reglagesVersJson(b, sizeof b);
  cReglages->setValue((uint8_t *)b, n); cReglages->notify();
}

// ---------- filtres de notifications ----------
static JsonDocument applis;
static void applisCharger() { String j = secretLire("applis"); if (j.length()) deserializeJson(applis, j); }
static bool filtre(const char *cle, const char *k) { JsonVariantConst v = applis[cle][k]; return v.isNull() ? (strcmp(k, "bip") != 0) : v.as<int>() != 0; }   // sans réglage : afficher et allumer, sans bip

// ---------- ANCS ----------
static uint8_t categorieEnCours[64]; static uint32_t uidsCategorie[64]; static uint8_t nbCat = 0;
static void demanderAttributs(uint32_t uid) {
  if (!ancsControle) return;
  // GetNotificationAttributes : AppIdentifier, Title (48 o), Message (150 o)
  uint8_t cmd[] = {0, (uint8_t)uid, (uint8_t)(uid >> 8), (uint8_t)(uid >> 16), (uint8_t)(uid >> 24), 0, 1, 48, 0, 3, 150, 0};
  ancsControle->writeValue(cmd, sizeof cmd, true);
}
static void cleApplication(const char *bundle, uint8_t cat, Notif &n) {
  struct { const char *bundle, *cle, *app; } T[] = {
    {"com.apple.MobileSMS", "msg", "MSG"}, {"com.apple.mobilecal", "cal", "CAL"}, {"com.apple.mobilemail", "mail", "MAIL"},
    {"com.apple.mobilephone", "tel", "TÉL"}, {"net.whatsapp.WhatsApp", "whatsapp", "WHATSAPP"}, {"com.burbn.instagram", "insta", "INSTA"}};
  for (auto &t : T) if (!strcmp(bundle, t.bundle)) { strcpy(n.cle, t.cle); strcpy(n.app, t.app); return; }
  // sinon, d’après la catégorie ANCS
  if (cat == 1 || cat == 2 || cat == 3) { strcpy(n.cle, "tel"); strcpy(n.app, "TÉL"); }
  else if (cat == 5) { strcpy(n.cle, "cal"); strcpy(n.app, "CAL"); }
  else if (cat == 6) { strcpy(n.cle, "mail"); strcpy(n.app, "MAIL"); }
  else { strcpy(n.cle, "autre"); const char *p = strrchr(bundle, '.'); snprintf(n.app, sizeof n.app, "%s", p ? p + 1 : "APPLI"); for (char *c = n.app; *c; c++) *c = toupper(*c); }
}
// les réponses peuvent arriver en plusieurs morceaux : on accumule
static uint8_t tampon[600]; static size_t lgTampon = 0;
static void ancsDonnees(const uint8_t *d, size_t n) {
  if (lgTampon + n > sizeof tampon) lgTampon = 0;
  memcpy(tampon + lgTampon, d, n); lgTampon += n;
  if (lgTampon < 5 || tampon[0] != 0) { lgTampon = 0; return; }
  uint32_t uid = tampon[1] | tampon[2] << 8 | tampon[3] << 16 | (uint32_t)tampon[4] << 24;
  char bundle[64] = "", titre[49] = "", msg[151] = ""; size_t p = 5; int lus = 0;
  while (p + 3 <= lgTampon && lus < 3) {
    uint8_t id = tampon[p]; uint16_t l = tampon[p + 1] | tampon[p + 2] << 8;
    if (p + 3 + l > lgTampon) return;       // attendre la suite
    char *dst = id == 0 ? bundle : id == 1 ? titre : msg; size_t max = id == 0 ? 63 : id == 1 ? 48 : 150;
    size_t k = l < max ? l : max; memcpy(dst, tampon + p + 3, k); dst[k] = 0;
    p += 3 + l; lus++;
  }
  if (lus < 3) return;
  lgTampon = 0;
  Serial.printf("ancs données : %s « %s »\n", bundle, titre);
  uint8_t cat = 0; for (int i = 0; i < nbCat; i++) if (uidsCategorie[i] == uid) cat = categorieEnCours[i];
  Notif nf; nf.uid = uid; cleApplication(bundle, cat, nf);
  if (!filtre(nf.cle, "voir")) return;
  strncpy(nf.titre, titre, sizeof nf.titre - 1); strncpy(nf.texte, msg, sizeof nf.texte - 1);
  for (char *c = nf.texte; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
  nf.quand = time(nullptr);
  nouvelleNotif(nf, filtre(nf.cle, "bip"), filtre(nf.cle, "ecran"));
}
static void ancsSource(const uint8_t *d, size_t n) {
  if (n < 8 || !S.r.iphone) return;
  uint8_t evt = d[0], flags = d[1], cat = d[2]; uint32_t uid = d[4] | d[5] << 8 | d[6] << 16 | (uint32_t)d[7] << 24;
  Serial.printf("ancs évènement %u, drapeaux 0x%02x, catégorie %u, uid %lu\n", evt, flags, cat, (unsigned long)uid);
  // ajoutée et pas ancienne. Les notifications « silencieuses » (0x01) ne sont plus écartées : l’iPhone en mode
  // silencieux ou sous Concentration marque ainsi tous ses messages, et rien n’arrivait sur la montre (21/12).
  if (evt == 0 && !(flags & 0x04)) {
    uint8_t i = nbCat++ % 64; uidsCategorie[i] = uid; categorieEnCours[i] = cat;
    demanderAttributs(uid);
  } else if (evt == 2) {                                   // retirée sur l’iPhone : lue
    for (int i = 0; i < S.nbNotifs; i++) if (S.notifs[i].uid == uid) S.notifs[i].lu = true;
  }
}

// ---------- AMS ----------
static void amsMaj(const uint8_t *d, size_t n) {
  if (n < 3) return;
  uint8_t ent = d[0], attr = d[1]; char v[64]; size_t k = n - 3 < 63 ? n - 3 : 63; memcpy(v, d + 3, k); v[k] = 0;
  Musique &M = S.musique; M.connue = true;
  if (ent == 0 && attr == 1) {        // PlaybackInfo : « état,vitesse,écoulé »
    int etat = 0; float vit = 0, ec = 0; sscanf(v, "%d,%f,%f", &etat, &vit, &ec);
    M.joue = etat == 1; M.ecoule = ec; M.recuA = millis();
  } else if (ent == 2 && attr == 0) strncpy(M.artiste, v, sizeof M.artiste - 1);
  else if (ent == 2 && attr == 2) strncpy(M.titre, v, sizeof M.titre - 1);
  else if (ent == 2 && attr == 3) M.duree = atof(v);
}
void amsCommande(uint8_t c) { S.amsErreur = !amsCommandeCar || !amsCommandeCar->writeValue(&c, 1, true); Serial.printf("AMS commande %d resultat %d\n", c, !S.amsErreur); }

// ---------- liaison avec l’iPhone ----------
static void iphoneAbonner() {
  NimBLERemoteService *s = iphone->getService(ANCS);
  if (s) {
    ancsControle = s->getCharacteristic(ANCS_CONTROLE);
    NimBLERemoteCharacteristic *src = s->getCharacteristic(ANCS_SOURCE), *don = s->getCharacteristic(ANCS_DONNEES);
    if (don) don->subscribe(true, [](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { poster(M_ANCS_DONNEES, 0, d, n); });
    if (src) src->subscribe(true, [](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { poster(M_ANCS_SOURCE, 0, d, n); });
  }
  NimBLERemoteService *a = iphone->getService(AMS);
  Serial.printf("AMS service %d\n", a != nullptr);
  if (a) {
    amsCommandeCar = a->getCharacteristic(AMS_COMMANDE);
    S.amsPret = amsCommandeCar != nullptr;
    NimBLERemoteCharacteristic *maj = a->getCharacteristic(AMS_MAJ);
    if (maj && maj->subscribe(true, [](NimBLERemoteCharacteristic *, uint8_t *d, size_t n, bool) { poster(M_AMS, 0, d, n); })) {
      uint8_t joueur[] = {0, 1}, morceau[] = {2, 0, 2, 3};
      bool j = maj->writeValue(joueur, sizeof joueur, true);
      bool m = maj->writeValue(morceau, sizeof morceau, true);
      Serial.printf("AMS lecteur %d piste %d\n", j, m);
    }
  }
  // heure de l’iPhone (Current Time Service) : année, mois, jour, h, min, s en heure locale
  NimBLERemoteService *c = iphone->getService(CTS);
  if (c) {
    NimBLERemoteCharacteristic *h = c->getCharacteristic(CTS_HEURE);
    if (h) {
      NimBLEAttValue v = h->readValue();
      if (v.length() >= 7) {
        struct tm t = {}; t.tm_year = (v[0] | v[1] << 8) - 1900; t.tm_mon = v[2] - 1; t.tm_mday = v[3];
        t.tm_hour = v[4]; t.tm_min = v[5]; t.tm_sec = v[6]; t.tm_isdst = -1;
        time_t q = mktime(&t); if (t.tm_year > 124) heureRegler(q);
      }
    }
  }
  S.iphoneRelie = true; bleEtatChange();
}

static void traiterCommande(const uint8_t *d, size_t n) {
  JsonDocument doc; if (deserializeJson(doc, (const char *)d, n)) return;
  const char *c = doc["c"] | "";
  if (!strcmp(c, "heure")) heureRegler((time_t)doc["t"].as<long long>());
  else if (!strcmp(c, "sonner")) { sonSerie(3, 1320, 80, 100); vibrerSerie(3, 250, 150); }
  else if (!strcmp(c, "essai-reveil")) { sonSerie(3, 1100, 80, 100); vibrerSerie(3, 400, 200); }
  else if (!strcmp(c, "wifi-choix")) reseauChoisir(doc["n"] | -1);   // -1 = automatique
  else if (!strcmp(c, "wifi")) {   // n : emplacement 0 à 4 (absent = 0, ancienne appli) ; ssid vide = retirer ce réseau
    int n = doc["n"] | 0;
    if (n >= 0 && n < NB_WIFI) { if (!(doc["ssid"] | "")[0] && reseauChoix() == n) secretEcrire("wifich", "-1"); char k[8]; snprintf(k, sizeof k, "wifi%d", n); secretEcrire(k, doc["ssid"] | ""); snprintf(k, sizeof k, "wifim%d", n); secretEcrire(k, doc["mdp"] | ""); reseauRelancer(); }
  }
  else if (!strcmp(c, "agenda")) {
    int n = doc["n"] | -1;
    if (n >= 0 && n < 8) { char k[8]; snprintf(k, sizeof k, "ical%d", n); secretEcrire(k, doc["url"] | ""); snprintf(k, sizeof k, "icaln%d", n); secretEcrire(k, doc["nom"] | ""); reseauAgendaRelire(); }
  }
  else if (!strcmp(c, "meteo")) { secretEcrire("ville", doc["ville"] | ""); secretEcrire("freq", String((int)(doc["freq"] | 30))); reseauMeteoOublierVille(); }
  contact();
}

// ---------- Bluetooth au ralenti la nuit ----------
// Valeurs prises dans les règles d’Apple pour les accessoires (QA1931) :
// intervalle min ≥ 15 ms, max × (latence + 1) ≤ 2 s, délai de supervision entre 2 et 6 s,
// intervalles d’annonce dans la liste d’Apple (211,25 ms le jour, 1 285 ms la nuit).
static void bleRythme(bool nuit) {
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  uint16_t ia = nuit ? 2056 : 338;                     // unités de 0,625 ms
  adv->setMinInterval(ia); adv->setMaxInterval(ia);
  if (adv->isAdvertising()) { adv->stop(); adv->start(); }
  for (uint16_t h : serveur->getPeerDevices()) {
    if (nuit) serveur->updateConnParams(h, 720, 960, 0, 600);   // 900 à 1 200 ms, supervision 6 s
    else serveur->updateConnParams(h, 72, 144, 1, 400);         // 90 à 180 ms, 1 événement sautable (4 avant : jusqu’à ~0,9 s de retard), 4 s
  }
}
static int nuitAvant = -1;   // -1 : rythme à (ré)appliquer, par ex. après une nouvelle connexion
void bleTick() {
  static uint32_t verif = 0;
  if (millis() - verif > 10000 || nuitAvant < 0) {
    verif = millis(); int n = nuitActive() || (economie() && !S.macRelie && S.ecran != E_MUSIQUE);
    if (n != nuitAvant) { nuitAvant = n; bleRythme(n); }
  }
  static Msg m;
  while (xQueueReceive(file, &m, 0) == pdTRUE) {
    switch (m.type) {
      case M_CONNEXION: {
        // l’iPhone se reconnaît à son service ANCS ; le Mac (appli web) n’en a pas
        // NimBLEServer réutilise un seul client et efface ses services à chaque getClient.
        if (iphone && m.handle != iphoneHandle) { S.macRelie = true; nuitAvant = -1; break; }
        NimBLEConnInfo info = serveur->getPeerInfoByHandle(m.handle);
        NimBLEClient *cl = serveur->getClient(info);
        if (cl && (cl->getService(ANCS) || cl->getService(AMS))) {
          iphone = cl; iphoneHandle = m.handle;
          if (info.isEncrypted()) iphoneAbonner(); else NimBLEDevice::startSecurity(m.handle);
        } else S.macRelie = true;
        nuitAvant = -1;   // appliquer le rythme du moment à cette connexion
        break;
      }
      case M_AUTH: if (m.handle == iphoneHandle && iphone) iphoneAbonner(); break;
      case M_DECONNEXION:
        if (m.handle == iphoneHandle) { iphone = nullptr; iphoneHandle = BLE_HS_CONN_HANDLE_NONE; ancsControle = amsCommandeCar = nullptr; S.amsPret = S.amsErreur = false; S.iphoneRelie = false; S.musique.connue = false; bleEtatChange(); }
        else S.macRelie = false;
        break;
      case M_REGLAGES:
        if (reglagesDepuisJson((const char *)m.data, m.n)) { reglagesSauver(); cReglages->setValue(m.data, m.n); contact(); }
        break;
      case M_COMMANDE: traiterCommande(m.data, m.n); break;
      case M_APPLIS: { String j((const char *)m.data, m.n); if (!deserializeJson(applis, j)) { secretEcrire("applis", j); cApplis->setValue(m.data, m.n); } break; }
      case M_ANCS_SOURCE: Serial.printf("ancs source %lu ms : ", (unsigned long)millis()); ancsSource(m.data, m.n); break;
      case M_ANCS_DONNEES: ancsDonnees(m.data, m.n); break;
      case M_AMS: amsMaj(m.data, m.n); break;
    }
  }
}

void bleDemarrer() {
  file = xQueueCreate(8, sizeof(Msg));
  applisCharger();
  NimBLEDevice::init("Lo-Res");
  NimBLEDevice::setMTU(247);
  NimBLEDevice::setSecurityAuth(true, false, true);              // liaison mémorisée, sans code (« Just Works »)
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
  serveur = NimBLEDevice::createServer();
  serveur->setCallbacks(new RappelsServeur());
  serveur->advertiseOnDisconnect(true);
  NimBLEService *svc = serveur->createService(UUID_LORES);
  cReglages = svc->createCharacteristic(UUID_REGLAGES, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::NOTIFY, 700);
  cEtat = svc->createCharacteristic(UUID_ETAT, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *cCommande = svc->createCharacteristic(UUID_COMMANDE, NIMBLE_PROPERTY::WRITE, 512);
  cApplis = svc->createCharacteristic(UUID_APPLIS, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::NOTIFY, 512);
  cReglages->setCallbacks(new RappelsEcriture(M_REGLAGES));
  cCommande->setCallbacks(new RappelsEcriture(M_COMMANDE));
  cApplis->setCallbacks(new RappelsEcriture(M_APPLIS));
  { static char b[700]; size_t n = reglagesVersJson(b, sizeof b); cReglages->setValue((uint8_t *)b, n); }
  { String j = secretLire("applis"); if (j.length()) cApplis->setValue(j); }
  majEtat(false);
  svc->start();

  // Annonce : la demande du service ANCS (« solicitation ») dans le paquet principal, pour que l’iPhone
  // propose la montre dans Réglages > Bluetooth ; nom et service Lo-Res en réponse au scan.
  // (essai du 21/12 : avec la demande seulement dans la réponse au scan, la montre n’apparaissait pas)
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  NimBLEAdvertisementData a, r;
  a.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  const uint8_t *u = ANCS.getValue();
  uint8_t sol[18] = {17, 0x15}; memcpy(sol + 2, u, 16);           // type 0x15 : liste d’UUID 128 bits sollicités
  a.addData(sol, sizeof sol);
  a.setAppearance(0x00C0);                                        // apparence « montre » (Generic Watch)
  r.setName("Lo-Res");
  r.addServiceUUID(NimBLEUUID(UUID_LORES));
  adv->setAdvertisementData(a); adv->setScanResponseData(r);
  adv->start();
}
