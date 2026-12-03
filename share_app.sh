#!/bin/bash
# Builds "Drone Synth.app" and packs it to share: build/Drone-Synth-macOS.zip, with how to open it.
# The app is not signed by Apple (no Developer ID), so macOS asks once before it opens it.
set -euo pipefail
cd "$(dirname "$0")"

./build_app.sh
OUT="build/share"
rm -rf "$OUT" build/Drone-Synth-macOS.zip
mkdir -p "$OUT"
ditto "build/Drone Synth.app" "$OUT/Drone Synth.app"
cat > "$OUT/Lees mij - Read me.txt" <<'TXT'
DRONE SYNTH (macOS 14 Sonoma or newer, Apple Silicon and Intel)

NEDERLANDS
1. Sleep "Drone Synth.app" naar de map Programma's.
2. Open de app. macOS zegt dat de app niet geopend kan worden (ze is niet ondertekend bij Apple). Klik "Gereed".
3. Open Systeeminstellingen > Privacy en beveiliging. Onderaan staat "Drone Synth werd geblokkeerd". Klik "Open toch" en bevestig.
Daarna opent de app gewoon. Spatiebalk start en stopt de drone, Cmd-komma opent de instellingen.
Een M-VAVE FM-1 met de Drone Synth-firmware koppelt zich vanzelf via USB.

ENGLISH
1. Drag "Drone Synth.app" into the Applications folder.
2. Open it. macOS says it cannot be opened (it is not signed with Apple). Click "Done".
3. Open System Settings > Privacy & Security. Near the bottom it says "Drone Synth was blocked". Click "Open Anyway" and confirm.
From then on it opens normally. Space starts and stops the drone, Cmd-comma opens Settings.
An M-VAVE FM-1 running the Drone Synth firmware links itself over USB.
TXT
ditto -c -k --sequesterRsrc "$OUT" build/Drone-Synth-macOS.zip
rm -rf "$OUT"
echo "Shared: $(pwd)/build/Drone-Synth-macOS.zip"
