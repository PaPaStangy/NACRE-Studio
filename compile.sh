#!/bin/bash
# Fabrique Nacre Studio pour Windows, depuis Linux.
#   ./compile.sh          programme et installateur, dans sortie/
#   ./compile.sh essai    programme seul, pour les essais sous Wine
# Il faut : mingw-w64, nlohmann-json3-dev, nsis, python3, unzip, curl.
set -euo pipefail; cd "$(dirname "$0")"
X=x86_64-w64-mingw32; ESSAI=${1:-}; V=$(tr -d ' \n' < VERSION); S=sortie
[[ $V =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "VERSION doit ressembler à 1.3.0"; exit 1; }
mkdir -p $S inc-systeme; ln -sfn /usr/include/nlohmann inc-systeme/nlohmann
outils/obs.sh; python3 outils/fenetre.py
sed "s/@VERSION@/$V/g;s/@V4@/${V//./,},0/g" outils/ressources.rc.modele > $S/ressources.rc
(cd $S && $X-windres ressources.rc -O coff -o ressources.o)
[ -f $S/libobs.a ] || $X-dlltool -d outils/obs.def -D obs.dll -l $S/libobs.a
for f in facedetectcnn facedetectcnn-data facedetectcnn-model; do [ $S/$f.o -nt inc/visage/$f.cpp ] || $X-g++ -O3 -c inc/visage/$f.cpp -o $S/$f.o; done
EXE=$S/NacreStudio$ESSAI.exe
$X-g++ -O2 -std=c++20 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000006 -DNS_VERSION="\"$V\"" ${ESSAI:+-DNS_WINE} -Wno-attributes -Iinc -Iinc/visage -Iinc-systeme -Iobs/code/libobs -mwindows -static \
  src/main.cpp $S/ressources.o $S/facedetect*.o -o $EXE -L$S -lobs -lws2_32 -lwinhttp -lcrypt32 -lole32 -luuid -lstrmiids -loleaut32 -lshell32 -lgdi32 -s
[ -z "$ESSAI" ] || exit 0
# Dossier du programme : fichiers officiels d'OBS, seulement les utiles, et Nacre Studio
O=obs/moteur; D=$S/programme; rm -rf $D; mkdir -p $D/bin/64bit $D/core $D/data
for f in obs.dll libobs-d3d11.dll libobs-winrt.dll w32-pthreads.dll zlib.dll libcurl.dll libx264-164.dll librist.dll srt.dll avcodec-62.dll avdevice-62.dll avfilter-11.dll avformat-62.dll avutil-60.dll swresample-6.dll swscale-9.dll obs-ffmpeg-mux.exe obs-nvenc-test.exe obs-amf-test.exe; do cp $O/bin/64bit/$f $D/bin/64bit/; done
for m in obs-x264 obs-nvenc obs-ffmpeg obs-outputs rtmp-services win-capture win-dshow win-wasapi obs-filters obs-transitions image-source nv-filters; do cp -r $O/core/$m $D/core/; done
cp -r $O/data/libobs $D/data/; find $D -name "*.pdb" -delete
find $D/core -path "*locale*" -name "*.ini" ! -name fr-FR.ini ! -name en-US.ini -delete
cp images/{fond,texte-pause,texte-fin}.png images/onest-*.ttf images/LICENCE-ONEST.txt $D/data/; cp $EXE $D/bin/64bit/NacreStudio.exe
cp LICENSE $S/LICENCE.txt; sed "s/@VERSION@/$V/" LISEZMOI.txt > $S/LISEZMOI.txt
rm -f $S/Nacre-Studio-code-source.zip; git ls-files -co --exclude-standard | zip -q $S/Nacre-Studio-code-source.zip -@
makensis -V2 -DVERSION=$V -DPAQUET=$D -DSORTIE=$S installateur.nsi
(cd $S && sha256sum Nacre-Studio-Installation.exe)
