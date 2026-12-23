#!/bin/sh
# Build HitLab.app into build/.
set -e
cd "$(dirname "$0")/.."
swift build -c release
bin=$(swift build -c release --show-bin-path)
app=build/HitLab.app
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp "$bin/HitLabApp" "$app/Contents/MacOS/HitLab"
cp "$bin/hitlab-cli" build/hitlab-cli
cp -R web "$app/Contents/Resources/web"
cp icon/HitLab.icns "$app/Contents/Resources/HitLab.icns"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>local.hitlab</string>
  <key>CFBundleName</key><string>HitLab</string>
  <key>CFBundleExecutable</key><string>HitLab</string>
  <key>CFBundleIconFile</key><string>HitLab</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSCameraUsageDescription</key><string>HitLab watches the ball leave the tee to measure each hit. Video stays on this Mac.</string>
</dict></plist>
PLIST
codesign --force --sign - "$app"
echo "Built $app"
