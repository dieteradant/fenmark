#!/bin/bash
# Builds SDL3 for older and Intel Macs into third_party/sdl3, which make-app.sh then uses.
#   packaging/build-sdl.sh /path/to/unpacked/SDL3-3.4.22
set -euo pipefail
SRC="$(cd "$1" && pwd)"
cd "$(dirname "$0")/.."
OUT="$PWD/third_party/sdl3"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cmake -S "$SRC" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" \
      -DCMAKE_OSX_DEPLOYMENT_TARGET="${MIN:-11.0}" -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
      -DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
      -DCMAKE_C_FLAGS="-ffile-prefix-map=$SRC=sdl" -DCMAKE_OBJC_FLAGS="-ffile-prefix-map=$SRC=sdl" \
      -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF > "$WORK/configure.log" || { tail -30 "$WORK/configure.log"; exit 1; }
cmake --build "$WORK/build" -j 8 > "$WORK/build.log" 2>&1 || { grep -E 'error' -A4 "$WORK/build.log" | head -40; exit 1; }
cmake --install "$WORK/build" --strip > /dev/null
cp "$SRC/LICENSE.txt" "$OUT/LICENSE.txt"
echo "$OUT: $(lipo -archs "$OUT/lib/libSDL3.0.dylib")"
