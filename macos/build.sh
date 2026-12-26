#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

APP_NAME="FluidCursor"
BUILD_DIR="build"
APP="$BUILD_DIR/$APP_NAME.app"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp Resources/Info.plist "$APP/Contents/Info.plist"
cp config.json "$APP/Contents/Resources/config.json"
if [ -f config-migrations.json ]; then
  cp config-migrations.json "$APP/Contents/Resources/config-migrations.json"
fi
cp Resources/FluidCursor.icns "$APP/Contents/Resources/FluidCursor.icns"

ARCH="${ARCH:-$(uname -m)}"
if [ "$ARCH" = "universal" ]; then
  echo "== compiling (arm64 + x86_64 universal) =="
  mkdir -p "$BUILD_DIR/slices"
  swiftc -O -swift-version 5 -target "arm64-apple-macos14.0" \
    -framework AppKit -framework Metal -framework QuartzCore -framework Carbon -framework ServiceManagement -framework UniformTypeIdentifiers \
    -o "$BUILD_DIR/slices/${APP_NAME}_arm64" \
    Sources/*.swift
  swiftc -O -swift-version 5 -target "x86_64-apple-macos14.0" \
    -framework AppKit -framework Metal -framework QuartzCore -framework Carbon -framework ServiceManagement -framework UniformTypeIdentifiers \
    -o "$BUILD_DIR/slices/${APP_NAME}_x86_64" \
    Sources/*.swift
  lipo -create \
    "$BUILD_DIR/slices/${APP_NAME}_arm64" \
    "$BUILD_DIR/slices/${APP_NAME}_x86_64" \
    -output "$APP/Contents/MacOS/$APP_NAME"
  rm -rf "$BUILD_DIR/slices"
else
  echo "== compiling ($ARCH) =="
  swiftc -O -swift-version 5 -target "${ARCH}-apple-macos14.0" \
    -framework AppKit -framework Metal -framework QuartzCore -framework Carbon -framework ServiceManagement -framework UniformTypeIdentifiers \
    -o "$APP/Contents/MacOS/$APP_NAME" \
    Sources/*.swift
fi

echo "== signing (ad-hoc) =="
codesign --force --sign - --timestamp=none "$APP" >/dev/null

echo "built: $(pwd)/$APP"
