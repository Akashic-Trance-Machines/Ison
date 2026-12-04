#!/bin/bash
# Builds "Ison.app" and packs it to share: build/Ison-macOS.zip, with how to open it.
# The app is not signed by Apple (no Developer ID), so macOS asks once before it opens it.
set -euo pipefail
cd "$(dirname "$0")"

./build_app.sh
./plugin/build_plugins.sh
OUT="build/share"
rm -rf "$OUT" build/Ison-macOS.zip
mkdir -p "$OUT"
ditto "build/Ison.app" "$OUT/Ison.app"
mkdir -p "$OUT/Plugins"
for b in Ison.component Ison.vst3 Ison.clap; do ditto "build/plugins/$b" "$OUT/Plugins/$b"; done
cat > "$OUT/Lees mij - Read me.txt" <<'TXT'
ISON, a drone choir synth (macOS 14 Sonoma or newer, Apple Silicon and Intel)

NEDERLANDS
1. Sleep "Ison.app" naar de map Programma's.
2. Open de app. macOS zegt dat de app niet geopend kan worden (ze is niet ondertekend bij Apple). Klik "Gereed".
3. Open Systeeminstellingen > Privacy en beveiliging. Onderaan staat "Ison werd geblokkeerd". Klik "Open toch" en bevestig.
Daarna opent de app gewoon. Spatiebalk start en stopt de drone, Cmd-komma opent de instellingen.
Een M-VAVE FM-1 met de Ison-firmware koppelt zich vanzelf via USB.

Plugins (map Plugins): zet Ison.component in ~/Library/Audio/Plug-Ins/Components, Ison.vst3 in ~/Library/Audio/Plug-Ins/VST3
en Ison.clap in ~/Library/Audio/Plug-Ins/CLAP (in Finder: Ga > Ga naar map...). Ook daar vraagt macOS de eerste keer
toestemming via Privacy en beveiliging.
De app heeft ook een Audio Unit v3 in zich: open Ison.app een keer, dan staat "Ison (AUv3)" in Logic en GarageBand.

ENGLISH
1. Drag "Ison.app" into the Applications folder.
2. Open it. macOS says it cannot be opened (it is not signed with Apple). Click "Done".
3. Open System Settings > Privacy & Security. Near the bottom it says "Ison was blocked". Click "Open Anyway" and confirm.
From then on it opens normally. Space starts and stops the drone, Cmd-comma opens Settings.
An M-VAVE FM-1 running the Ison firmware links itself over USB.

Plugins (the Plugins folder): put Ison.component in ~/Library/Audio/Plug-Ins/Components, Ison.vst3 in
~/Library/Audio/Plug-Ins/VST3 and Ison.clap in ~/Library/Audio/Plug-Ins/CLAP (Finder: Go > Go to Folder...). macOS asks
for these the first time too, in Privacy & Security.
The app holds an Audio Unit v3 too: open Ison.app once and "Ison (AUv3)" is in Logic and GarageBand.

Manual: https://akashic-trance-machines.github.io/Ison/manual/
TXT
ditto -c -k --sequesterRsrc "$OUT" build/Ison-macOS.zip
rm -rf "$OUT"
echo "Shared: $(pwd)/build/Ison-macOS.zip"
