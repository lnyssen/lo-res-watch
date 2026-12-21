# Protocole Bluetooth Lo-Res (appli ↔ montre)

Contrat entre cette page (Web Bluetooth) et le firmware de la montre Waveshare ESP32-S3-Touch-AMOLED-2.06.
La montre s’annonce sous un nom qui commence par `Lo-Res` et expose un service GATT perso.
Tous les messages sont du **JSON en UTF-8**, au plus **512 octets** par écriture.

| Rôle | UUID | Propriétés |
|---|---|---|
| Service Lo-Res | `9e1bab22-832b-4165-b176-a4951e955fcd` | |
| Réglages | `bf46b159-deb2-4730-88ae-6d73b72f8374` | lecture, écriture, notification |
| État | `4a215933-d78a-4874-bb04-81dd7dbbe64b` | lecture, notification |
| Commande | `ddcae8ec-9d02-4263-a91b-2236eda968b8` | écriture |
| Applis (filtres de notifications) | `b8fda103-24bd-4de1-b166-e869a154bf43` | lecture, écriture, notification |

## Réglages
L’appli écrit l’objet complet ; la montre le garde en flash et le renvoie en notification quand on change un réglage sur la montre.

```json
{"cadran":"signal","accent":"aucun","accentPerso":"#8570ff","secondes":true,"meteoCadran":true,"notifCadran":true,
 "lum":80,"sons":true,"vib":true,"aod":false,"lever":true,"veille":"8","retourner":true,
 "ndd":true,"nddDe":"22:30","nddA":"07:00","eco":"auto",
 "reveilActif":true,"revH":"07:30","jours":[1,1,1,1,1,0,0],"repousser":true,
 "rappel":true,"rappelH":"21:00","seuil":30,
 "tramActif":true,"nuit":"23:00-07:00","tramH":["07:00-09:30","17:00-19:30"],"lumAuto":true}
```
- `cadran` : `signal` | `binaire` | `journee` | `lissajous`
- `accent` : `aucun` | `violet` (#8570FF) | `bleu` (#4AA8FF) | `menthe` (#3FD9A0) | `ambre` (#FFB23F) | `rose` (#FF6FB5) | `perso` (couleur dans `accentPerso`, `#rrggbb`). Le rouge #FF5A4F reste réservé à la batterie faible.
- `tramActif` : affiche ou non l’écran Tram. Les arrêts passent par la commande `trams` (ci-dessous). Une ancienne appli qui envoie encore `tramArret`, `tramLigne`, `tramSens`, `tramMarche` voit cet arrêt repris comme premier arrêt, si la montre n’en a aucun.
- `eco` : `auto` (sous 20 %) | `oui` | `non`
- Le JSON des réglages doit rester sous 512 octets (taille maximale d’une caractéristique BLE) : d’où l’écriture courte des heures.
- `nuit` : heures de nuit `"HH:MM-HH:MM"`, `""` = désactivé. Écran au minimum (5 s, 20 %), ni poignet levé ni toujours allumé, notifications en silence, Wi-Fi coupé, Bluetooth au ralenti ; le réveil sonne.
- `tramH` : deux plages `"HH:MM-HH:MM"` (`""` = plage désactivée). Les horaires STIB sont demandés automatiquement quand l’écran Tram est ouvert dans une plage choisie. Un toucher sur cet écran permet une demande ponctuelle hors plage.
- `lumAuto` : pas de capteur de lumière sur la carte ; après le coucher du soleil (Bruxelles), luminosité au tiers de `lum` (10 % au moins).
- `veille` : secondes avant extinction (`"5"`, `"8"`, `"15"`)
- `jours` : lundi → dimanche, 1 = le réveil sonne

## État (montre → appli)
```json
{"batt":78,"charge":false,"iphone":true,"version":"0.1"}
```
Notifié quand la batterie change d’au moins 1 %, au branchement du câble et à la (dé)connexion de l’iPhone.

## Commande (appli → montre)
| `c` | Champs | Effet |
|---|---|---|
| `heure` | `t` (secondes Unix), `tz` (minutes par rapport à UTC) | règle l’horloge, envoyé à chaque connexion |
| `sonner` | | trois bips courts |
| `essai-reveil` | | joue le réveil une fois |
| `wifi` | `n` (0 à 4), `ssid`, `mdp` | enregistre le réseau à l’emplacement `n` (absent = 0) ; `ssid` vide = retirer ; le mot de passe n’est jamais renvoyé. En automatique, la montre prend le premier emplacement à portée : l’ordre est l’ordre de préférence |
| `wifi-choix` | `n` | `-1` = automatique, sinon seulement l’emplacement `n` ; aussi réglable sur la montre (Réglages › Réseau Wi-Fi), gardé après redémarrage |
| `stib-cle` | `cle` | enregistre la clé de l’API STIB (portail Belgian Mobility) ; jamais renvoyée |
| `meteo` | `ville`, `freq` (minutes) | ville et fréquence de la météo |
| `trams` | `l` : liste d’au plus 4 `{arret, ligne, sens, marche}` | arrêts de tram tels qu’écrits par Laurent ; la montre retrouve chaque identifiant d’arrêt STIB et le garde ; `marche` = minutes à pied, pour « Pars maintenant » ; l’appli renvoie la liste à chaque connexion |
| `agenda` | `n` (0 à 7), `nom`, `url` | lien privé iCal (https) d’un agenda et son nom court ; `url` vide = retirer cet agenda ; le lien n’est jamais renvoyé |

## Applis
```json
{"msg":{"voir":1,"ecran":1,"bip":1},"cal":{"voir":1,"ecran":1,"bip":1},"mail":{"voir":1,"ecran":0,"bip":0}}
```
Clé = appli de l’iPhone. Le firmware fait la correspondance avec l’identifiant ANCS (par exemple `com.apple.MobileSMS` → `msg`). `voir` = gardée dans la liste ; `ecran` = allume l’écran (bandeau) ; `bip` = bipe. Clé absente : afficher et allumer, sans bip.

## Écrans visibles

Le champ facultatif `m` vaut 0 par défaut. Chaque bit à 1 masque un écran. Les valeurs à additionner sont 2 (notifications), 4 (météo), 16 (agenda), 32 (minuteur), 64 (musique), 128 (chronomètre) et 256 (réveil). Le tram utilise toujours `tramActif`. Le cadran et les réglages restent accessibles. Si le message dépasse 512 octets, les booléens sont transmis en 0 ou 1.
