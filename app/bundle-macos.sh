#!/bin/bash
# Builds the release app and wraps it as "RFID Reader Config.app" (macOS).
#   ./bundle-macos.sh            -> target/release/RFID Reader Config.app
# Copy that .app to /Applications (or anywhere) and double-click it.
# CI passes BIN=<prebuilt binary> OUT=<dir> to wrap a universal binary instead.
set -euo pipefail
cd "$(dirname "$0")"
if [ -z "${BIN:-}" ]; then
  cargo build --release --bin rfid-config
  BIN=target/release/rfid-config
fi
APP="${OUT:-target/release}/RFID Reader Config.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS"
cp "$BIN" "$APP/Contents/MacOS/rfid-config"
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>RFID Reader Config</string>
  <key>CFBundleDisplayName</key><string>RFID Reader Config</string>
  <key>CFBundleIdentifier</key><string>local.rfidreader.config</string>
  <key>CFBundleExecutable</key><string>rfid-config</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleVersion</key><string>$(grep -m1 '^version' Cargo.toml | cut -d'"' -f2)</string>
  <key>CFBundleShortVersionString</key><string>$(grep -m1 '^version' Cargo.toml | cut -d'"' -f2)</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
PLIST
echo "built: $(pwd)/$APP"
