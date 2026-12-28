#!/bin/bash
# Compile le simulateur Mac (build/MPCSeq.app) et les outils de test.
set -e
cd "$(dirname "$0")"
mkdir -p build
CORE="core/dsp.h core/*.cpp"
FLAGS="-std=c++17 -O2 -Wall -Wextra -DJOSSLINK_DATE=$(date +%d/%m/%Y)"

APP=build/MPCSeq.app
mkdir -p "$APP/Contents/MacOS"
cat > "$APP/Contents/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>MPCSeq</string>
  <key>CFBundleIdentifier</key><string>local.mpcseq.simulator</string>
  <key>CFBundleExecutable</key><string>MPCSeq</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>0.1</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSMicrophoneUsageDescription</key><string>MPCSeq enregistre des samples depuis l'entrée audio.</string>
</dict></plist>
EOF
clang++ $FLAGS -fobjc-arc -o "$APP/Contents/MacOS/MPCSeq" platform/mac/main.mm core/*.cpp \
    -framework Cocoa -framework AudioToolbox -framework CoreAudio -framework CoreMIDI -framework QuartzCore
codesign --force --sign - "$APP" 2>/dev/null || true
clang++ $FLAGS -o build/render_test tools/render_test.cpp core/*.cpp
clang++ $FLAGS -o build/screenshot tools/screenshot.cpp core/*.cpp
clang++ $FLAGS -o build/sampler_test tools/sampler_test.cpp core/*.cpp
clang++ $FLAGS -o build/midi_test tools/midi_test.cpp core/*.cpp
clang++ $FLAGS -o build/boot_frames tools/boot_frames.cpp core/*.cpp
clang++ $FLAGS -o build/editor_test tools/editor_test.cpp core/*.cpp
clang++ $FLAGS -o build/project_test tools/project_test.cpp core/*.cpp
clang++ $FLAGS -o build/synth_test tools/synth_test.cpp core/*.cpp
clang++ $FLAGS -o build/flac_test tools/flac_test.cpp core/*.cpp
clang++ $FLAGS -o build/joss_test tools/joss_test.cpp core/*.cpp
clang++ $FLAGS -o build/library_test tools/library_test.cpp core/*.cpp
echo "OK : open $APP"
