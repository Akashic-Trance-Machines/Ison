#!/bin/bash
# Builds "Ison.app" into ./build, with the Audio Unit v3 inside it (works with only the Command Line Tools).
set -euo pipefail
cd "$(dirname "$0")"

# one binary for Apple Silicon and Intel Macs (macOS 14 and newer)
ARCHS=(--arch arm64 --arch x86_64)
swift build -c release "${ARCHS[@]}"
BIN="$(swift build -c release "${ARCHS[@]}" --show-bin-path)/Ison"

APP="build/Ison.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BIN" "$APP/Contents/MacOS/Ison"

ICONSET="build/AppIcon.iconset"
if [ ! -f build/AppIcon.icns ]; then
    swift tools/make_icon.swift "$ICONSET"
    iconutil -c icns "$ICONSET" -o build/AppIcon.icns
    rm -rf "$ICONSET"
fi
cp build/AppIcon.icns "$APP/Contents/Resources/AppIcon.icns"

# the Audio Unit v3 (plugin/auv3): an app extension inside the app, which macOS registers when the app is opened.
# It runs in the app sandbox, as macOS asks of an Audio Unit extension (signed ad hoc, like the app).
APPEX="$APP/Contents/PlugIns/IsonAU.appex"
mkdir -p "$APPEX/Contents/MacOS"
cp "$(dirname "$BIN")/IsonAU" "$APPEX/Contents/MacOS/IsonAU"
cp plugin/auv3/Info.plist "$APPEX/Contents/Info.plist"
codesign --force --sign - --entitlements plugin/auv3/IsonAU.entitlements "$APPEX" >/dev/null

# the FM-1 installer (FM1Flasher.swift): fm1-base's web installer scripts (MPL-2.0) and the newest Ison release package
# (fm1-base: tools/build.py ../fm1 --release X.Y), when there is one
mkdir -p "$APP/Contents/Resources/fm1"
cp fm1-base/web/fm1ports.js fm1-base/web/fm1pkg.js fm1-base/web/fm1ota.js "$APP/Contents/Resources/fm1/"
PKG="$(ls fm1/build/ison-*.fwsc 2>/dev/null | sort -V | tail -1 || true)"
if [ -n "$PKG" ]; then cp "$PKG" "$APP/Contents/Resources/fm1/"; else echo "note: no fm1/build/ison-X.Y.fwsc: the app installs only packages picked by hand"; fi

cat > "$APP/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Ison</string>
    <key>CFBundleDisplayName</key><string>Ison</string>
    <key>CFBundleIdentifier</key><string>com.akashictrancemachines.ison</string>
    <key>CFBundleExecutable</key><string>Ison</string>
    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>1.1</string>
    <key>CFBundleVersion</key><string>2</string>
    <key>LSMinimumSystemVersion</key><string>14.0</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.music</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSMicrophoneUsageDescription</key><string>Ison plays what you play into it (a flute, a voice) through its reverb, over the drone.</string>
    <key>NSPrincipalClass</key><string>NSApplication</string>
</dict>
</plist>
PLIST

codesign --force --sign - "$APP" >/dev/null   # (not --deep: the extension keeps its own entitlements)
echo "Built: $(pwd)/$APP (with the Audio Unit v3, aumu Isn3 AkTM)"
