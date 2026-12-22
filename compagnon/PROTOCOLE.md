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
{"cadran":"affiche","typo":"dm","accent":"corail","accentPerso":"#8570ff","secondes":true,"meteoCadran":true,"notifCadran":true,
 "lum":80,"sons":true,"vib":true,"aod":false,"lever":true,"veille":"8","retourner":true,
 "ndd":true,"nddDe":"22:30","nddA":"07:00","eco":"auto",
 "reveilActif":true,"revH":"07:30","jours":[1,1,1,1,1,0,0],"repousser":true,
 "rappel":true,"rappelH":"21:00","seuil":30,
 "o":"24578","m":0,"nuit":"23:00-07:00","lumAuto":true}
```
- `cadran` : `affiche` | `suisse` | `grille` | `lissajous` (cadrans « Casio arty », 2.0)
- `typo` : `dm` (DM Sans ExtraBold) | `space` (Space Grotesk Bold) | `sora` (Sora Bold)
- `accent` : `corail` (#FF7A6E, par défaut) | `aucun` (blanc) | `violet` (#8570FF) | `bleu` (#4AA8FF) | `menthe` (#3FD9A0) | `ambre` (#FFB23F) | `rose` (#FF6FB5) | `perso` (couleur dans `accentPerso`, `#rrggbb`). Le rouge #FF5A4F reste réservé à la batterie faible.
- `eco` : `auto` (sous 20 %) | `oui` | `non`
- Le JSON des réglages doit rester sous 512 octets (taille maximale d’une caractéristique BLE) : d’où l’écriture courte des heures.
- `nuit` : heures de nuit `"HH:MM-HH:MM"`, `""` = désactivé. Wi-Fi coupé, écran atténué. Le tactile reste actif. Le cadran permanent et le lever du poignet sont suspendus pendant ces heures.
- `lumAuto` : pas de capteur de lumière sur la carte ; après le coucher du soleil (Bruxelles), luminosité au tiers de `lum` (10 % au moins).
- `veille` : secondes avant extinction (`"5"`, `"8"`, `"15"`)
- `jours` : lundi → dimanche, 1 = le réveil sonne

## État (montre → appli)
```json
{"batt":78,"charge":false,"iphone":true,"version":"1.4"}
```
Notifié quand la batterie change d’au moins 1 %, au branchement du câble et à la (dé)connexion de l’iPhone.

## Commande (appli → montre)
| `c` | Champs | Effet |
|---|---|---|
| `heure` | `t` (secondes Unix), `tz` (minutes par rapport à UTC) | règle l’horloge, envoyé à chaque connexion |
| `sonner` | | trois bips courts |
| `essai-reveil` | | joue le réveil une fois |
| `wifi` | `n` (0 à 4), `ssid`, `mdp` | enregistre le réseau à l’emplacement `n` (absent = 0) ; `ssid` vide = retirer ; le mot de passe n’est jamais renvoyé. En automatique, la montre prend le premier emplacement à portée : l’ordre est l’ordre de préférence |
| `wifi-choix` | `n` | `-1` = automatique, sinon seulement l’emplacement `n` ; gardé après redémarrage |
| `meteo` | `ville` | changement de ville et actualisation. Horaires fixes à 7 h, 12 h et 17 h à Bruxelles (et sur demande depuis l’écran météo), hors mode nuit |
| `agenda` | `n` (0 à 7), `nom`, `url` | lien privé iCal (https) d’un agenda et son nom court ; `url` vide = retirer cet agenda ; le lien n’est jamais renvoyé |

## Applis
```json
{"msg":{"voir":1,"ecran":1,"bip":1},"cal":{"voir":1,"ecran":1,"bip":1},"mail":{"voir":1,"ecran":0,"bip":0}}
```
Clé = appli de l’iPhone. Le firmware fait la correspondance avec l’identifiant ANCS (par exemple `com.apple.MobileSMS` → `msg`). `voir` = gardée dans la liste ; `ecran` = allume l’écran (bandeau) ; `bip` = bipe. Clé absente : afficher et allumer, sans bip.

## Écrans visibles

Le champ facultatif `m` vaut 0 par défaut. Chaque bit à 1 masque un écran. Les valeurs à additionner sont 2 (notifications), 4 (météo), 8 (ciel), 16 (agenda), 32 (minuteur), 128 (chronomètre) et 256 (réveil). Le cadran et les réglages restent accessibles. Si le message dépasse 512 octets, les booléens sont transmis en 0 ou 1.

Le champ `o` est une permutation de `24578`. Chaque chiffre désigne un écran dans le cycle entre le cadran et les réglages. Le numéro 6 est réservé. L’écran Ciel (3) ferme le cycle quand il n’est pas masqué. Les notifications restent accessibles par un glissement vertical.

Le champ `min` contient huit durées en minutes de 1 à 99. Les champs `iphone` et `wifi` activent la réception des notifications et les synchronisations réseau. Le champ `casio` (vrai ou faux) active le mode Casio : Bluetooth et Wi-Fi éteints, sommeil profond dès que l’écran s’éteint, réveil par un bouton ou à l’heure du réveil. Une fois la montre dans ce mode, l’appli ne peut plus la joindre : on le quitte depuis les Réglages de la montre.
