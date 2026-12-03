#!/bin/bash
# Puts Ison's site together in site/ (GitHub Pages): fm1-base's make_site.py makes install/ (the web installer), emu/
# (the firmware in the browser), words/, fonts/ and firmware/ from the newest release package; site-src/ adds the
# front page, the manual, the style and the pictures. Needs a release build and the emulator:
#   (cd fm1-base && python3 tools/build.py ../fm1 --release X.Y && python3 tools/build.py ../fm1 --web)
set -euo pipefail
cd "$(dirname "$0")/.."
PKG="$(ls fm1/build/ison-*.fwsc | sort -V | tail -1)"
VER="$(basename "$PKG" .fwsc)"; VER="${VER#ison-}"
PY="python3"; command -v uv >/dev/null && PY="uv run python"
(cd fm1-base && $PY tools/make_site.py ../fm1 "../$PKG" "$VER" ../site)
cp -R site-src/. site/
# the synth itself in the browser (webapp/: the engine as WebAssembly), at app/
[ -f webapp/ison.wasm ] || ./webapp/build.sh
mkdir -p site/app
cp webapp/index.html webapp/app.css webapp/app.js webapp/worklet.js webapp/ison.wasm webapp/sw.js \
   webapp/manifest.webmanifest webapp/icon-192.png webapp/icon-512.png site/app/
echo "Site: $(pwd)/site (version $VER)"
