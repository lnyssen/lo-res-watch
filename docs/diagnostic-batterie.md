# Diagnostic de la batterie (22 décembre 2026)

Laurent : « de 100 à 0 en deux heures » (version Codex 1.5.1), puis « 39 % en moins d’une heure » (version 1.6).
Ce document rassemble ce qui est vérifié, ce qui est estimé, et la façon de le mesurer.

## Ce qui est vérifié

- **Batterie** : Waveshare recommande une lithium 3,7 V de **400 mAh**, format 4 × 27 × 28 mm, prise MX1.25
  ([FAQ Waveshare](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/FAQ)). L’étiquette de la batterie livrée n’a pas été lue.
- **Autonomie annoncée par Waveshare** avec cette batterie : environ 1 h écran allumé à fond, 3 à 4 h écran éteint,
  environ 6 h dans leur meilleur mode économe. Une montre qui se vide en 2 h n’est donc pas en panne.
- **Jauge de l’AXP2101** : elle donnait 16 % à 3,95 V. La FAQ Waveshare dit elle-même que ce pourcentage n’est qu’indicatif
  et qu’il faut se fier à la tension. Depuis la 1.6, le pourcentage est calculé à partir de la tension.
- **Pas de mesure de courant** : l’AXP2101 de cette carte ne donne que la tension. La consommation se déduit de la pente de la tension.
- **Gestion d’énergie du processeur** : le cœur Arduino ESP32 3.3.11 est compilé **sans** `CONFIG_PM_ENABLE`, sans « tickless idle »
  et sans `CONFIG_BT_CTRL_MODEM_SLEEP` (vérifié dans `esp32s3-libs/3.3.11/sdkconfig`). Le processeur ne peut donc jamais dormir
  tant que le Bluetooth tourne : il reste éveillé à 80 MHz, écran éteint compris.
- **Alimentations** (schéma V1.0) : l’écran (VCI et VDDIO) est sur le 3,3 V principal (DCDC1), comme le processeur.
  On ne peut pas couper l’écran par une alimentation séparée ; `displayOff()` envoie DISPOFF puis SLPIN (sommeil de la dalle).
  Au démarrage, toutes les sorties de l’AXP2101 sont allumées sauf DCDC5 ; les autres ne semblent rien alimenter d’important.
- **Envoi à l’écran** : seule la bande de lignes qui a changé est envoyée (pas d’envoi complet chaque seconde).
- **Wi-Fi** : coupé hors des relevés (météo et agenda à 7 h, 12 h et 17 h depuis la 1.6 ; chaque heure en 1.5.1).

## Classement des postes de consommation (estimations, à confirmer par le banc d’essai)

| Rang | Poste | Part estimée | Indice | Correction | Gain attendu |
|---|---|---|---|---|---|
| 1 | Écran allumé (80 %, cadran) | la plus grosse dès qu’il est allumé : de l’ordre de 100 mA ou plus | Waveshare : 1 h écran à fond contre 3 à 4 h éteint | délai de veille court (5 à 8 s), luminosité 50–60 %, moins d’allumages par erreur (poignet levé) | proportionnel au temps d’écran ; à lire dans le journal |
| 2 | Processeur jamais endormi (Bluetooth actif) | plusieurs dizaines de mA, en continu | réglages du cœur Arduino (ci-dessus) ; Waveshare : 3 à 4 h écran éteint | recompiler les bibliothèques ESP-IDF avec gestion d’énergie et « modem sleep » Bluetooth ; ou Bluetooth coupé hors connexion | le plus gros gain possible (phase 4 du banc) |
| 3 | Toujours allumé (si activé) | dizaines de mA en continu | à lire dans le journal (secondes d’écran = 60 chaque minute) | le laisser coupé, ou plus sombre | important si l’option est active |
| 4 | Allumages par erreur (poignet levé en marchant) | dépend de l’usage | compteur « allumages » du journal (1.6.1) | seuils plus stricts si le compteur est élevé | à mesurer |
| 5 | Wi-Fi | fort quand il est allumé, faible en moyenne | secondes de Wi-Fi dans le journal | 3 relevés par jour (fait en 1.6) | faible à moyen |
| 6 | Bus I2S vers le codec audio | quelques mA, en continu | le bus tournait en permanence depuis le démarrage | ouvert seulement pendant un bip (fait en 1.6.1) | quelques mA |
| 7 | Accéléromètre, tactile, horloge, sorties inutilisées de l’AXP2101 | moins de 1 mA au total | fiches des composants | rien à faire pour l’instant | négligeable |

## Corrections appliquées

- 1.6 : météo et agenda 3 fois par jour, pourcentage calculé depuis la tension, processeur à 160 MHz écran allumé (240 avant),
  journal par minute.
- 1.6.1 : bus I2S du codec coupé hors bips ; compteur d’allumages et numéro de phase dans le journal ; banc d’essai.

## Banc d’essai (1.6.1)

Commande `b` sur le port série, montre branchée : le banc démarre quand on débranche le câble. Poser la montre à plat, sans la toucher.

1. Écran éteint, Bluetooth relié : 20 min
2. Écran allumé à 80 % sur le cadran : 15 min
3. Toujours allumé à 20 % : 20 min
4. Bluetooth coupé, processeur en sommeil léger : jusqu’au rebranchement (20 min au moins)

Wi-Fi coupé pendant tout le banc. Au rebranchement, le journal s’imprime (colonne « phase »). `r` redémarre la montre ensuite
(le Bluetooth revient).

Lecture : avec 400 mAh, 1 % de charge ≈ 4 mAh ≈ 1,5 à 2 mV autour de 3,8 V. Une pente de 1 mV par minute correspond
à environ 150 mA ; une pente de 1 mV en 10 minutes, à environ 15 mA. Les phases courtes et peu gourmandes restent imprécises.

## Format du journal

`J minute mV % jauge écran_s wifi_s allumages phase iphone câble`, une ligne par minute, 12 heures en mémoire vive.
`j` sur le port série réimprime tout.

## Résultats

### Journal du 22/12 au matin (version 1.6, porté au poignet) — `mesures/journal-1.6-22dec-matin.txt`

Colonnes de cette version : `J minute mV % jauge écran_s wifi_s iphone câble`.

- Débranchée à la minute 17 (4 103 mV). **L’écran est resté allumé 60 s sur 60 chaque minute jusqu’à la minute 71** :
  le mode toujours allumé était actif. De 4 103 à 3 684 mV (environ 100 % → 21 %) en 54 minutes, soit de l’ordre de
  300 mA en moyenne, ce qui rejoint le chiffre de Waveshare (1 h écran allumé à fond).
- À la minute 72, le pourcentage passe sous 20 % : le mode économie automatique coupe le toujours allumé, l’écran s’éteint.
- Écran éteint (minutes 73 à 97) : de 3 675 à 3 600 mV en 24 minutes. Converti avec la courbe, de l’ordre de 100 mA,
  mais la courbe est imprécise si bas et la tension remonte après une forte décharge : chiffre à confirmer par le banc.
- iPhone jamais relié pendant ce test (colonne iphone = 0) : la montre annonçait en Bluetooth sans connexion.
- **Conclusion provisoire : le toujours allumé a vidé la batterie.** Le processeur éveillé consomme ensuite, mais beaucoup moins.

### Banc d’essai

Deux bancs le 22/12, montre posée à plat, Wi-Fi coupé, iPhone non relié (Bluetooth en annonce seule).
Journaux : `mesures/banc-1.6.1-22dec.txt` et `mesures/banc-1.7-22dec.txt`. Pourcentages tirés de la
tension (table LiPo de `materiel.cpp`) : ce sont des estimations, pas une mesure de courant.

| Situation | 1.6.1 (avant) | 1.7 (après) | Autonomie 1.6.1 | Autonomie 1.7 |
|---|---|---|---|---|
| Écran éteint, Bluetooth allumé | 41 %/h (97 → 84 % en 19 min) | 19 %/h (96 → 90 % en 19 min) | 2 h 25 | 5 h 15 |
| Écran allumé à 80 % | non mesuré (bug du banc) | 69 %/h (88 → 72 % en 14 min) | — | 1 h 25 |
| Toujours allumé à 20 % | 73 %/h (68 → 45 % en 19 min) | 13 à 19 %/h (72 → 68 % en 19 min, tension remontée après la phase écran) | 1 h 20 | 5 à 7 h |
| Bluetooth coupé, sommeil léger | quasi plat sur 5 min | 12 %/h (66 → 53 % en 66 min) | — | 8 h 20 |

Ce qui a fait la différence en 1.7 : le sommeil léger automatique du processeur avec le Bluetooth (construction
PlatformIO, `CONFIG_PM_ENABLE`, « modem sleep ») et, en toujours allumé, le mode « idle » de la dalle (0x39).
Le bug de la phase écran allumé (écart de temps non signé dans `enVeille`) est corrigé en 1.7.

Pistes suivantes, par ordre de gain attendu :
1. Le plancher sans Bluetooth (12 %/h) vient des périphériques : toucher FT3168 en mode « monitor »,
   IMU à cadence réduite, puis un essai rail par rail. À mesurer une par une.
2. Le Bluetooth coûte encore environ 7 %/h : annonces plus espacées écran éteint, intervalle de connexion plus
   long quand l’iPhone est relié (à mesurer avec l’iPhone connecté).
3. Le relevé du toucher et des boutons toutes les 160 ms : passer au tout-interruption si le gain se voit.
