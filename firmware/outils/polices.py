#!/usr/bin/env python3
"""Génère firmware/lores_montre/polices.h à partir des TTF de firmware/polices/.

Chaque glyphe est stocké en niveaux de 4 bits (16 niveaux d’opacité) : les bords
des lettres sont lissés, sans lueur ni dégradé ajouté. Sur fond noir, la montre
mélange simplement la couleur du texte avec le pixel déjà dessiné.

Usage : python3 firmware/outils/polices.py   (demande Pillow et fontTools)
"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTFont

RACINE = Path(__file__).resolve().parents[1]
DOSSIER = RACINE / "polices"
SORTIE = RACINE / "lores_montre" / "polices.h"


SATOSHI = Path.home() / "Library/Fonts/Satoshi-Variable.ttf"

TEXTE = (
    [chr(c) for c in range(0x20, 0x7F)]
    + [chr(c) for c in range(0xA0, 0x100)]
    + list("’‘“”…−–ŒœΔ▲▼→")
)
CHIFFRES = list("0123456789:,.° −-")

# nom C, fichier, graisse (None = police fixe), taille en px, jeu de caractères
POLICES = [
    ("M12", SATOSHI, 500, 12, TEXTE),
    ("M13", SATOSHI, 500, 13, TEXTE),
    ("M15", SATOSHI, 500, 15, TEXTE),
    ("M18", SATOSHI, 500, 18, TEXTE),
    ("M24", SATOSHI, 500, 24, TEXTE),
    ("M30", SATOSHI, 500, 30, TEXTE),
    ("M44", SATOSHI, 500, 44, CHIFFRES + list("ÉCOAPRSUN")),
    ("I17", SATOSHI, 400, 17, TEXTE),
    ("I20", SATOSHI, 400, 20, TEXTE),
    ("I22", SATOSHI, 600, 22, TEXTE),
    ("I34", SATOSHI, 700, 34, TEXTE),
    # gros chiffres pleins (taille = 5,4 × s de la maquette)
    ("D54", SATOSHI, 600, 54, CHIFFRES),
    ("D65", SATOSHI, 600, 65, CHIFFRES),
    ("D86", SATOSHI, 600, 86, CHIFFRES),
    ("D97", SATOSHI, 600, 97, CHIFFRES),
    ("D108", SATOSHI, 600, 108, CHIFFRES),
]


# Typos « Casio arty » (22/12), au choix dans l’appli et sur la montre : toutes sous licence SIL OFL.
# Gambarino (licence Fontshare) n’y est pas : le dépôt est public.
F = Path.home() / "Library/Fonts"
ARTY_TYPOS = [
    ("DM", F / "DMSans-ExtraBold.ttf", None),
    ("SG", F / "SpaceGrotesk-VariableFont_wght.ttf", 700),
    ("SO", F / "Sora-Bold.ttf", None),
]
CH = list("0123456789:")
ARTY = []
for pre, fichier, graisse in ARTY_TYPOS:
    ARTY += [
        (f"A{pre}24", fichier, graisse, 24, TEXTE),
        (f"A{pre}28", fichier, graisse, 28, TEXTE),
        (f"A{pre}C80", fichier, graisse, 80, CH),
        (f"A{pre}C124", fichier, graisse, 124, CH),
        (f"A{pre}C190", fichier, graisse, 190, CH),
    ]
SORTIE_ARTY = RACINE / "lores_montre" / "polices_arty.h"


def charger(fichier, graisse, taille):
    f = ImageFont.truetype(str(fichier), taille)
    if graisse is not None:
        f.set_variation_by_axes([graisse])
    return f


def glyphe(police, car):
    gauche, haut, droite, bas = police.getbbox(car, anchor="ls")
    avance = round(police.getlength(car))
    w, h = max(0, droite - gauche), max(0, bas - haut)
    if w == 0 or h == 0:
        return dict(w=0, h=0, dx=0, dy=0, avance=avance, data=b"")
    img = Image.new("L", (w, h), 0)
    ImageDraw.Draw(img).text((-gauche, -haut), car, font=police, fill=255, anchor="ls")
    px = img.tobytes()
    niveaux = [(v * 15 + 127) // 255 for v in px]
    if len(niveaux) % 2:
        niveaux.append(0)
    data = bytes((niveaux[i] << 4) | niveaux[i + 1] for i in range(0, len(niveaux), 2))
    assert w < 256 and h < 256 and -128 <= gauche < 128 and -1000 <= haut < 128 and avance < 256, car
    return dict(w=w, h=h, dx=gauche, dy=haut, avance=avance, data=data)


def main():
    ecrire(POLICES, SORTIE, "Satoshi Variable, Indian Type Foundry.")
    ecrire(ARTY, SORTIE_ARTY, "DM Sans, Space Grotesk, Sora (SIL Open Font License 1.1).")


def ecrire(POLICES, SORTIE, credit):
    out = [
        "// Fichier généré par firmware/outils/polices.py : ne pas modifier à la main.",
        f"// Polices : {credit}",
        "#pragma once",
        "#include <stdint.h>",
        '#include "police.h"',
        "",
    ]
    total = 0
    for nom, fichier, graisse, taille, jeu in POLICES:
        cmap = TTFont(str(fichier)).getBestCmap()
        police = charger(fichier, graisse, taille)
        asc, desc = police.getmetrics()
        cars = sorted({c for c in jeu if ord(c) in cmap or c == " "}, key=ord)
        bitmap, glyphes = bytearray(), []
        for c in cars:
            g = glyphe(police, c)
            if c.isdecimal() and (nom.startswith(("D","M")) or "C" in nom[3:]):
                # Chasse constante, y compris si Pillow ne propose pas OpenType.
                largeur = round(taille * .63)
                g["dx"] += (largeur - g["avance"]) // 2
                g["avance"] = largeur
            glyphes.append((ord(c), len(bitmap), g))
            bitmap += g["data"]
        total += len(bitmap)
        out.append(f"static const uint8_t {nom}_bits[] = {{")
        for i in range(0, len(bitmap), 24):
            out.append("  " + ",".join(f"0x{b:02x}" for b in bitmap[i:i + 24]) + ",")
        out.append("  0};")
        out.append(f"static const Glyphe {nom}_glyphes[] = {{")
        for code, off, g in glyphes:
            out.append(f"  {{0x{code:04x},{off},{g['w']},{g['h']},{g['dx']},{g['dy']},{g['avance']}}},")
        out.append("};")
        out.append(
            f"static const Police {nom} = {{{nom}_bits, {nom}_glyphes, {len(glyphes)}, {asc}, {desc}}};"
        )
        out.append("")
    SORTIE.write_text("\n".join(out), encoding="utf-8")
    print(f"{SORTIE.name} : {len(POLICES)} polices, {total // 1024} Kio de glyphes")


if __name__ == "__main__":
    main()
