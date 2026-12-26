#!/bin/bash
# Télécharge le moteur officiel d'OBS Studio (programme et code) et vérifie ses empreintes.
set -euo pipefail; cd "$(dirname "$0")/.."; V=33.0.3; mkdir -p obs; cd obs
[ -f obs.zip ] || curl -fsSL -o obs.zip "https://github.com/obsproject/obs-studio/releases/download/$V/OBS-Studio-$V-Windows-x64.zip"
echo "18a68c325adbda6f6082d5281021a8d1e35a6432842800618e8690b71925c107  obs.zip" | sha256sum -c -
[ -d moteur ] || { mkdir moteur; unzip -q obs.zip -d moteur; }
[ -d code ] || { curl -fsSL -o code.tgz "https://codeload.github.com/obsproject/obs-studio/tar.gz/refs/tags/$V"; mkdir code; tar xzf code.tgz -C code --strip-components=1; }
