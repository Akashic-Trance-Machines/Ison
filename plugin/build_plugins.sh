#!/bin/bash
# Builds Ison as plugins into build/plugins: Ison.clap (CLAP), Ison.vst3 (VST3) and Ison.component (Audio Unit v2),
# for Apple Silicon and Intel, macOS 14 and newer. --install copies them into ~/Library/Audio/Plug-Ins.
# The SDKs (CLAP, clap-wrapper, VST3, AudioUnitSDK) are fetched into plugin/deps the first time.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
DEPS="$ROOT/plugin/deps"
OUT="$ROOT/build/plugins"

mkdir -p "$DEPS"
fetch() { [ -d "$DEPS/$1" ] || git clone -q --depth 1 ${3:-} "$2" "$DEPS/$1"; }
# the versions clap-wrapper is made for (its cmake/base_sdks.cmake)
fetch clap https://github.com/free-audio/clap.git "--branch 1.2.10"
fetch clap-wrapper https://github.com/free-audio/clap-wrapper.git
fetch vst3sdk https://github.com/steinbergmedia/vst3sdk.git "--branch v3.8.0_build_66 --recursive --shallow-submodules"
fetch AudioUnitSDK https://github.com/apple/AudioUnitSDK.git "--branch AudioUnitSDK-1.1.0"

# the CLAP: the engine, the plugin's C side and the app's face, one library
ARCHS=(--arch arm64 --arch x86_64)
swift build -c release "${ARCHS[@]}" --product IsonPlugin
LIB="$(swift build -c release "${ARCHS[@]}" --show-bin-path)/libIsonPlugin.dylib"

rm -rf "$OUT"
CLAP="$OUT/Ison.clap"
mkdir -p "$CLAP/Contents/MacOS"
cp "$LIB" "$CLAP/Contents/MacOS/Ison"
install_name_tool -id "@loader_path/Ison" "$CLAP/Contents/MacOS/Ison" 2>/dev/null
cat > "$CLAP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Ison</string>
    <key>CFBundleIdentifier</key><string>com.akashictrancemachines.ison.clap</string>
    <key>CFBundleExecutable</key><string>Ison</string>
    <key>CFBundlePackageType</key><string>BNDL</string>
    <key>CFBundleShortVersionString</key><string>1.2.0</string>
    <key>CFBundleVersion</key><string>3</string>
    <key>LSMinimumSystemVersion</key><string>14.0</string>
</dict>
</plist>
PLIST
codesign --force --sign - "$CLAP" >/dev/null

# the VST3 and the AU around it (clap-wrapper)
for f in vst3 auv2; do
    cmake -S plugin/wrap -B "build/plugin-cmake-$f" -G Ninja -DCMAKE_BUILD_TYPE=Release -DISON_FORMAT=$f \
        -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DISON_CLAP="$CLAP" >/dev/null
    cmake --build "build/plugin-cmake-$f" --target ison_$f
done
for b in Ison.vst3 Ison.component; do
    src="$(find build/plugin-cmake-vst3 build/plugin-cmake-auv2 -maxdepth 3 -name "$b" -type d | head -1)"
    [ -n "$src" ] || { echo "no $b built"; exit 1; }
    ditto "$src" "$OUT/$b"
    # the AU's own Info.plist (its AudioComponents entry): with Ninja, CMake writes a plain one over it
    [ "$b" = Ison.component ] && cp build/plugin-cmake-auv2/ison_auv2-build-helper-output/auv2_Info.plist "$OUT/$b/Contents/Info.plist"
    # the CLAP inside, always this build's (CMake copies it only when the wrapper itself is rebuilt)
    rm -rf "$OUT/$b/Contents/PlugIns/Ison.clap"
    mkdir -p "$OUT/$b/Contents/PlugIns"
    ditto "$CLAP" "$OUT/$b/Contents/PlugIns/Ison.clap"
    codesign --force --deep --sign - "$OUT/$b" >/dev/null
done
echo "Built: $OUT/Ison.clap, Ison.vst3, Ison.component"

if [ "${1:-}" = "--install" ]; then
    P="$HOME/Library/Audio/Plug-Ins"
    mkdir -p "$P/CLAP" "$P/VST3" "$P/Components"
    rm -rf "$P/CLAP/Ison.clap" "$P/VST3/Ison.vst3" "$P/Components/Ison.component"
    ditto "$OUT/Ison.clap" "$P/CLAP/Ison.clap"
    ditto "$OUT/Ison.vst3" "$P/VST3/Ison.vst3"
    ditto "$OUT/Ison.component" "$P/Components/Ison.component"
    killall -9 AudioComponentRegistrar 2>/dev/null || true   # (hosts see the new Audio Unit at once)
    echo "Installed in $P (CLAP, VST3, Components)"
fi
