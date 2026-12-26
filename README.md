# Nacre Studio

Un logiciel Windows pour streamer et enregistrer tes parties, simple à utiliser. Il s'appuie sur le moteur d'OBS Studio.

**[Télécharger la dernière version](https://github.com/PaPaStangy/NACRE-Studio/releases/latest)** : prends le fichier `Nacre-Studio-Installation.exe`.

## Ce qu'il fait

- Direct sur Twitch et YouTube, et image verticale par caméra virtuelle pour TikTok.
- Direct en 1080p et vidéo en 1440p en même temps.
- Scènes Jeu, Discussion, Pause et Fin, à arranger librement.
- Tchat réuni, titre commun, alertes.
- Réglage de la webcam avec une analyse automatique.
- Outils pour les let's play : épisodes, chapitres, son séparé, 30 dernières secondes.
- Mises à jour automatiques, jamais pendant un direct ou une vidéo.

Il se complète avec [Nacre](https://github.com/PaPaStangy/NACRE), le mélangeur de son. Les deux restent séparés.

## Il faut

Windows 10 ou 11 en 64 bits, et de préférence une carte graphique NVIDIA RTX.

L'installateur n'est pas signé : Windows peut afficher un avertissement au premier lancement.

## Vie privée

Les clés de stream restent sur le PC, chiffrées par Windows. Le logiciel contacte seulement les plateformes reliées, et GitHub pour chercher les mises à jour.

## Fabriquer le logiciel soi-même

Sous Linux, avec `mingw-w64`, `nlohmann-json3-dev`, `nsis`, `python3`, `unzip`, `zip` et `curl` :

```
./compile.sh
```

L'installateur arrive dans `sortie/`. Pour publier une version : changer `VERSION` et `NOUVEAUTES.md`, puis envoyer une étiquette `v1.3.0`. GitHub fabrique et publie l'installateur.

## Licence

GPL, version 2 ou ultérieure (voir `LICENSE`). Nacre Studio utilise des fichiers non modifiés d'[OBS Studio](https://github.com/obsproject/obs-studio) 33.0.3. Il n'est ni fait ni approuvé par l'équipe d'OBS. La recherche de visage vient de libfacedetection (voir `LICENCE-VISAGE.txt`), et la police Onest est sous licence OFL.
