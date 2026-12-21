# Firmware de la montre Lo-Res (version 0.1, pas encore essayé sur la montre)

Montre : **Waveshare ESP32-S3-Touch-AMOLED-2.06**. Maquette de référence : `montre/picot-montre-glitch.html` (dossier du projet). Contrat Bluetooth avec l’appli : [`compagnon/PROTOCOLE.md`](../compagnon/PROTOCOLE.md).

![Les écrans rendus par le firmware](apercu.png)

L’image ci-dessus est dessinée **par le code du firmware lui-même**, compilé sur ordinateur (`outils/apercu.sh`) : c’est ce que l’écran devrait afficher, avant même d’avoir la montre.

## Ce que fait cette version

| Écran | Source des données |
|---|---|
| Cadran (Signal, Binaire, Journée, Lissajous, économie, toujours allumé) | horloge sur pile PCF85063, heure de l’iPhone, NTP |
| Notifications, bannière, bip | iPhone en Bluetooth (ANCS), filtres de l’appli |
| Wi-Fi | jusqu’à 5 réseaux (maison, boulot, partage de connexion de l’iPhone en dernier), 2,4 GHz seulement ; en auto le premier de la liste à portée, ou un réseau imposé (appli ou Réglages › Réseau Wi-Fi) ; hors de portée, nouvel essai à 1, 2, 5, 10 puis 30 min |
| Météo | Wi-Fi, Open-Meteo (sans clé), ville réglée dans l’appli |
| Tram | Wi-Fi, API STIB (clé Belgian Mobility envoyée par l’appli), jusqu’à 4 arrêts : un appel par arrêt à l’ouverture de l’écran Tram puis par minute, seulement aux heures choisies |
| Agenda | Wi-Fi, liens privés iCal (Google, Outlook), jusqu’à 8 agendas ; sinon alertes du Calendrier de l’iPhone (ANCS) |
| Minuteur, Chrono, Réveil | sur la montre ; réveil réglable aussi depuis l’appli |
| Musique | iPhone en Bluetooth (AMS) : titre, artiste, lecture, pause, suivant |
| Réglages | 12 réglages, gardés en flash et renvoyés à l’appli |

Aussi : poignet levé (accéléromètre QMI8658), montre retournée = silence, mode économie (auto sous 20 %), rappel de recharge, batterie visible partout et rouge sous 20 %, accent couleur réglable. Aucune lueur, aucun dégradé, aucune bande glitch, pas de voix.

**Pas dans cette version** : « Trouver mon iPhone » (l’iPhone ne permet pas de le faire sonner sans une appli à lui), le mode veille profonde du processeur (la montre baisse seulement sa fréquence et éteint l’écran).

## Matériel vérifié (sources)

Tout vient du [wiki Waveshare](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06) et du [dépôt d’exemples Waveshare](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06) (`examples/arduino`) :

- écran CO5300, QSPI : CS 12, horloge 11, données 4 à 7, reset 8, décalage de colonne 22 ;
- tactile FT3168 (adresse I2C 0x38), I2C SDA 15 / SCL 14, interruption 38, reset 9 ;
- IMU QMI8658, RTC PCF85063, gestion d’énergie AXP2101 sur le même bus I2C ;
- audio ES8311 en I2S (MCLK 16, BCLK 41, LRCK 45, sortie 40, entrée 42), ampli activé par GPIO46 ;
- boutons : BOOT = GPIO0 (bas = appuyé), PWR lu sur GPIO10 (haut = appuyé), 6 s sur PWR = arrêt ;
- 8 Mo de PSRAM, 32 Mo de flash.

Pour ANCS et AMS, les identifiants viennent des spécifications Apple, recoupés avec la bibliothèque [Bumble de Google](https://github.com/google/bumble) (`bumble/gatt.py`, `profiles/ancs.py`, `profiles/ams.py`).

## À vérifier sur la vraie montre

1. Quel bouton est en haut : pour l’instant PWR = écran suivant, BOOT = retour au cadran.
2. Le sens de l’accéléromètre (constante `IMU_SIGNE_Z` dans `materiel.cpp`) pour le poignet levé et la montre retournée.
3. L’association avec l’iPhone : la montre devrait apparaître dans **Réglages > Bluetooth** de l’iPhone.
4. L’API STIB : l’adresse vient d’une intégration Home Assistant ([danito/hacs-stib-mivb](https://github.com/danito/hacs-stib-mivb)), pas de la documentation officielle. À confirmer avec ta clé.
5. La lecture des agendas : répétitions DAILY, WEEKLY, MONTHLY, YEARLY, exceptions et rendez-vous déplacés sont gérés ; une heure avec un autre fuseau que Bruxelles est lue comme heure de Bruxelles.
6. La consommation réelle (autonomie) et le volume des bips.

## Installer (à faire avec Claude, une étape à la fois)

Réglages de carte (wiki Waveshare) : carte **ESP32S3 Dev Module**, cœur **esp32 d’Espressif 3.3.11**, USB CDC On Boot **Enabled**, Flash Size **32MB**, PSRAM **OPI PSRAM**, Partition Scheme **32M Flash (4.8MB APP/22MB FATFS)**.

Bibliothèques (gestionnaire de bibliothèques de l’Arduino IDE, versions avec lesquelles ce code compile) :

| Bibliothèque | Version |
|---|---|
| GFX Library for Arduino | 1.6.9 (la 1.6.0 ne compile plus avec le cœur 3.3.11) |
| SensorLib | 0.3.1 |
| XPowersLib | 0.3.0 |
| NimBLE-Arduino | 2.6.0 |
| ArduinoJson | 7.4.3 |

En ligne de commande (ce que Claude utilise) :

```sh
arduino-cli compile --fqbn "esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=32M,PSRAM=opi,PartitionScheme=app5M_fat24M_32MB" firmware/lores_montre
```

## Organisation du code

| Fichier | Rôle |
|---|---|
| `lores_montre.ino` | point d’entrée Arduino (vide) |
| `principal.cpp` | `setup()` et `loop()` : allumage, veille, rythme d’affichage |
| `ecrans.cpp` | tous les écrans et les gestes, portés de la maquette (compile aussi sur ordinateur) |
| `dessin.cpp` | image en PSRAM, rectangles, texte lissé, gros chiffres |
| `polices.h` | polices générées par `outils/polices.py` (IBM Plex Mono, Inter Tight, licence OFL) |
| `materiel.cpp` | tactile, boutons, batterie, accéléromètre, RTC, bips |
| `ble.cpp` | service Lo-Res, ANCS, AMS, heure de l’iPhone |
| `reseau.cpp` | Wi-Fi, NTP, Open-Meteo, STIB, agendas iCal |
| `ical.cpp` | lecture des agendas iCal ligne par ligne, rendez-vous du jour (compile aussi sur ordinateur) |
| `reglages.cpp` | JSON des réglages, sauvegarde en flash |
| `es8311.*` | pilote du codec audio (Espressif, Apache 2.0, copié de l’exemple Waveshare 08_ES8311) |

## Économie de batterie

- Heures de nuit (23 h – 7 h par défaut) : écran 5 s et 20 % au plus, pas de poignet levé ni de toujours allumé, notifications listées en silence, Wi-Fi coupé, Bluetooth au ralenti (annonce toutes les 1 285 ms, connexion à 900–1 200 ms). Le réveil sonne.
- Le jour, connexion Bluetooth à 90–180 ms avec 4 événements sautables. Valeurs choisies dans les règles d’Apple pour les accessoires ([QA1931](https://developer.apple.com/library/archive/qa/qa1931/_index.html)) ; l’iPhone peut les refuser, à vérifier sur la montre.
- Tram à la demande, notifications qui n’allument pas l’écran (réglable par appli), luminosité auto selon le soleil (pas de capteur de lumière sur la carte : absent de la fiche Waveshare).
- Autonomie : estimée dans l’appli à partir des relevés de batterie réels, après au moins 1 h et 3 % de baisse.

## À faire

- Vérifier les certificats HTTPS (pour l’instant `setInsecure()`).
- Veille légère du processeur quand l’écran est éteint, pour l’autonomie.
- Mise à jour du firmware depuis l’appli (ESP Web Tools), prévue dans `compagnon/`.
