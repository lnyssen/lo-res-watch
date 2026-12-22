#!/bin/bash
# Dessine tous les écrans du firmware sur l’ordinateur (même code que la montre)
# et assemble une planche : firmware/apercu.png. Demande g++ et Python avec Pillow.
set -e
ICI="$(cd "$(dirname "$0")" && pwd)"
TMP="$(mktemp -d)"
g++ -std=c++17 -O1 -DLORES_HOTE -I"$ICI/../lores_montre" "$ICI/apercu.cpp" "$ICI/../lores_montre/ecrans.cpp" "$ICI/../lores_montre/dessin.cpp" "$ICI/../lores_montre/ical.cpp" -o "$TMP/apercu"
"$TMP/apercu" "$TMP"
python3 - "$TMP" "$ICI/../apercu.png" "$ICI/../../compagnon/apercus" <<'PY'
import sys, glob
from PIL import Image
fs = sorted(glob.glob(sys.argv[1] + "/*.ppm")); ims = [Image.open(f) for f in fs]
import os
os.makedirs(sys.argv[3],exist_ok=True)
for path, im in zip(fs,ims):
    name=os.path.basename(path).split('.')[0]
    if name[:2].isdigit(): name=name[3:]
    im.save(os.path.join(sys.argv[3],name+'.png'))
cols = 5; rows = (len(ims) + cols - 1) // cols
planche = Image.new("RGB", (cols * 420, rows * 512), (40, 40, 40))
for i, im in enumerate(ims): planche.paste(im, ((i % cols) * 420 + 5, (i // cols) * 512 + 5))
planche.save(sys.argv[2]); print(sys.argv[2])
PY
