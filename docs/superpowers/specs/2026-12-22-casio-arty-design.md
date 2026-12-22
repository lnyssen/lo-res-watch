# Lo-Res « Casio arty » : conception

Date : 22 décembre 2026. Validé par Laurent le 22/12 à 16 h 48 (« j’aime les 4 de la version douce avec le choix possible de typo et accent colors ») et à 16 h 49 (toujours allumé en option).

## Intention

Une montre lo-fi qu’on oublie : peu de fonctions, des cadrans qui ressemblent à de petites affiches, et une batterie qui tient des jours. L’esprit des montres numériques simples, sans en copier aucune : pas de segments ni de pixels, des chiffres lisses et doux.

## Objectifs

- Quatre cadrans doux, au choix sur la montre (Réglages > Cadran) et dans l’appli.
- Trois typos au choix (montre et appli), une couleur d’accent au choix.
- Fonctions : réveil, chrono, minuteur, réglages ; un petit écran « Ciel » (lune, lever et coucher du soleil).
- La montre dort dès que l’écran s’éteint et se réveille au bouton. Bouton du haut 2 s : appli joignable 3 min.
- « Toujours allumé » en option, désactivé par défaut.

## Hors champ

Notifications, météo, agenda, personnage ou humeur, effets glitch, dégradés et lueurs, podomètre.

## Pistes envisagées

1. **Planche segments et pixels** (chiffres 7 segments, matrice de points) : écartée, « pas le côté pixel ».
2. **Planche douce** (chiffres lisses, formes arrondies, un accent) : retenue.
3. **Cadran chargé avec lune et soleil** : écarté, « je n’aime pas la nouvelle version avec la lune » ; la lune et le soleil passent sur un écran à part.

## Décisions

- **Cadrans** (410 × 502, fond noir, rien dans les coins arrondis du bas, texte de 18 px au moins, « 78% », sans l’année) :
  1. Affiche du jour : l’heure en grand, cinq formes arrondies tirées de la date (une à l’accent), le réveil s’il est actif.
  2. Affiche suisse : « 16 » en haut, « 42 » en bas, très grands, une barre à l’accent, le jour et la date à gauche.
  3. Grille douce : l’heure posée sur une grille de points ronds, un seul point à l’accent.
  4. Lissajous : une figure en trait fin tirée de l’heure, l’heure dessous, le rapport à l’accent.
- **Typos** (licence SIL OFL, pour pouvoir les intégrer au micrologiciel d’un dépôt public) : DM Sans ExtraBold (par défaut), Space Grotesk Bold, Sora Bold. Gambarino écartée : licence Fontshare, une seule graisse.
- **Accent** : Corail #FF7A6E (par défaut), Violet #8570FF, Bleu #4AA8FF, Menthe #3FD9A0, Ambre #FFB23F, Rose #FF6FB5, Blanc (aucun accent).
- **Rien ne bouge** sur les cadrans : l’écran ne se redessine qu’à la minute (sauf chrono en marche et réveil qui sonne).
- **Toujours allumé** : quand il est actif, la montre ne passe pas en sommeil profond ; la dalle passe en mode économe (8 couleurs), l’heure seule en gris, décalée de quelques pixels chaque minute contre le marquage, mise à jour une fois par minute, processeur en sommeil léger entre deux. Les boutons rallument le cadran complet. Coût annoncé dans l’appli : environ 6 à 7 h de batterie.

## Laissé au constructeur

Positions exactes au pixel, tirage des formes de l’affiche du jour, rapport de Lissajous en fonction de l’heure, nom des phases de lune.
