#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
app=build/TuZhu.app
mkdir -p "$app/Contents/"{MacOS,Resources}
cp macos/Info.plist "$app/Contents/"
cp LICENSE "$app/Contents/Resources/"
icons=build/TuZhu.iconset
mkdir -p "$icons"
for size in 16 32 128 256 512; do
    sips -z "$size" "$size" assets/logo.png --out "$icons/icon_${size}x${size}.png" >/dev/null
    sips -z "$((size*2))" "$((size*2))" assets/logo.png --out "$icons/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$icons" -o "$app/Contents/Resources/TuZhu.icns"
clang++ -arch arm64 -arch x86_64 -std=c++17 -O2 -Wall -fobjc-arc -mmacosx-version-min=14.0 -Isrc \
    macos/main.mm src/model.cpp -framework Cocoa -framework Carbon -framework ScreenCaptureKit \
    -o "$app/Contents/MacOS/TuZhu"
codesign --force --sign - "$app"
if [[ ${1:-} == --test ]]; then
    clang++ -std=c++17 -Isrc src/model.cpp tests/model_test.cpp -o build/model_test
    build/model_test
    clang++ -std=c++17 -DTUZHU_TEST -Wall -fobjc-arc -mmacosx-version-min=14.0 -Isrc \
        macos/main.mm src/model.cpp -framework Cocoa -framework Carbon -framework ScreenCaptureKit \
        -o build/canvas_test
    build/canvas_test -interface 1 -annotations 2
    build/canvas_test -interface 2 -annotations 1
fi
