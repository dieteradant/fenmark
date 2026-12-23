#!/bin/bash
# Builds dist/Fenmark.app and a zip to share. Everything the game needs goes inside.
#   packaging/make-app.sh
#   SDL_PREFIX=/path/to/sdl packaging/make-app.sh    use another SDL3 (for older Macs, say)
#   SIGN_ID="Developer ID Application: ..."          sign with a certificate
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION=1.4
if [ -z "${SDL_PREFIX:-}" ]; then
    # Prefer our own SDL (see build-sdl.sh); Homebrew's runs only on recent Apple silicon Macs.
    if [ -f third_party/sdl3/lib/libSDL3.0.dylib ]; then SDL_PREFIX="$PWD/third_party/sdl3"; else SDL_PREFIX=$(brew --prefix sdl3); fi
fi
LIB="$SDL_PREFIX/lib/libSDL3.0.dylib"
# The app can run only where its SDL can.
MIN=$(vtool -show-build "$LIB" | awk '/minos/{print $2}' | sort -V | tail -1)
ARCHS=$(lipo -archs "$LIB" | xargs)

cmake -S . -B build/package -DSDL3_DIR="$SDL_PREFIX/lib/cmake/SDL3" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN" -DCMAKE_SKIP_RPATH=ON \
      -DCMAKE_OSX_ARCHITECTURES="${ARCHS// /;}" >/dev/null
cmake --build build/package -j 8 --target fenmark | grep -E 'error|warning' || true

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
APP="$STAGE/Fenmark/Fenmark.app"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks" "$APP/Contents/Resources"
cp build/package/fenmark "$APP/Contents/MacOS/Fenmark"
cp "$LIB" "$APP/Contents/Frameworks/libSDL3.0.dylib"
cp packaging/Fenmark.icns "$APP/Contents/Resources/"
cp "$SDL_PREFIX/LICENSE.txt" "$APP/Contents/Resources/SDL3-LICENSE.txt"
cp LICENSE "$APP/Contents/Resources/LICENSE.txt"
chmod u+w "$APP/Contents/Frameworks/libSDL3.0.dylib"
strip -x "$APP/Contents/MacOS/Fenmark"

OLD=$(otool -L "$APP/Contents/MacOS/Fenmark" | awk '/libSDL3/{print $1; exit}')
install_name_tool -change "$OLD" @executable_path/../Frameworks/libSDL3.0.dylib "$APP/Contents/MacOS/Fenmark" 2>/dev/null
install_name_tool -id @executable_path/../Frameworks/libSDL3.0.dylib "$APP/Contents/Frameworks/libSDL3.0.dylib" 2>/dev/null

cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Fenmark</string>
  <key>CFBundleDisplayName</key><string>Fenmark</string>
  <key>CFBundleIdentifier</key><string>local.fenmark</string>
  <key>CFBundleExecutable</key><string>Fenmark</string>
  <key>CFBundleIconFile</key><string>Fenmark</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VERSION</string>
  <key>CFBundleVersion</key><string>$VERSION</string>
  <key>LSMinimumSystemVersion</key><string>$MIN</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.strategy-games</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSLocalNetworkUsageDescription</key><string>Fenmark uses your network to find and play matches with people nearby.</string>
</dict></plist>
PLIST
plutil -lint "$APP/Contents/Info.plist" >/dev/null

xattr -cr "$APP"
codesign --force --sign "${SIGN_ID:--}" "$APP/Contents/Frameworks/libSDL3.0.dylib"
codesign --force --sign "${SIGN_ID:--}" "$APP"
codesign --verify --strict --deep "$APP"

# Nothing may still point at this computer.
if otool -L "$APP/Contents/MacOS/Fenmark" "$APP/Contents/Frameworks/libSDL3.0.dylib" | grep -E '^[[:space:]]+(/opt|/usr/local|/Users)'; then
    echo "still depends on files outside the app" >&2; exit 1
fi
if grep -rlaF "$HOME" "$APP"; then
    echo "contains the path of your home folder" >&2; exit 1
fi

case "$ARCHS" in *x86_64*) KIND="Apple silicon or Intel Macs";; *) KIND="Macs with Apple silicon (M1 or newer)";; esac
sed -e "s/@MIN@/$MIN/" -e "s/@ARCHS@/$KIND/" packaging/how-to-open.txt > "$STAGE/Fenmark/How to open.txt"
cp LICENSE "$STAGE/Fenmark/License.txt"
mkdir -p dist
rm -rf dist/Fenmark.app dist/Fenmark-$VERSION.zip
ditto -c -k --norsrc --keepParent "$STAGE/Fenmark" "dist/Fenmark-$VERSION.zip"
ditto "$APP" dist/Fenmark.app
echo "dist/Fenmark-$VERSION.zip: macOS $MIN or later, $KIND"
