#!/usr/bin/env bash
# build-mingw.sh - cross-compiles LoLChampionRoulette.exe with MinGW-w64 (Linux CI / sanity build).
# The supported way to build is Visual Studio (LoLChampionRoulette.sln); this script exists so the
# Windows host can be compiled and the release zip produced without a Windows machine.
#
# usage: tools/build-mingw.sh <webview2-include-dir> <WebView2Loader.dll (x64)> [out-dir]
#   <webview2-include-dir>  folder containing WebView2.h (build/native/include of the NuGet package)
#   <WebView2Loader.dll>    build/native/x64/WebView2Loader.dll of the NuGet package
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WV2_INC="$1"
WV2_DLL="$2"
OUT="${3:-$ROOT/build/mingw}"
CXX=${CXX:-x86_64-w64-mingw32-g++}
WINDRES=${WINDRES:-x86_64-w64-mingw32-windres}

mkdir -p "$OUT/obj" "$OUT/shim"
# WebView2.h includes "EventToken.h"; MinGW ships it in lower case.
echo '#include <eventtoken.h>' > "$OUT/shim/EventToken.h"

SRC="$ROOT/src/LoLChampionRoulette"
FLAGS=(-std=c++17 -O2 -DNDEBUG -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -municode
       -Wall -Wextra -Wno-unknown-pragmas -Wno-unused-parameter -Wno-cast-function-type -I"$ROOT/third_party" -I"$WV2_INC" -I"$OUT/shim")

objs=()
for f in "$SRC"/Core/*.cpp "$SRC"/Platform/*.cpp; do
  o="$OUT/obj/$(basename "${f%.cpp}").o"
  echo "  CXX $(basename "$f")"
  "$CXX" "${FLAGS[@]}" -c "$f" -o "$o"
  objs+=("$o")
done
echo "  RC  app.rc"
"$WINDRES" -I"$SRC/Resources" "$SRC/Resources/app.rc" -O coff -o "$OUT/obj/app.res.o"

echo "  LD  LoLChampionRoulette.exe"
"$CXX" -municode -mwindows -static -s -o "$OUT/LoLChampionRoulette.exe" "${objs[@]}" "$OUT/obj/app.res.o" \
  "$WV2_DLL" -lole32 -loleaut32 -lshlwapi -lshell32 -lwinhttp -ldwmapi -luuid -lgdi32 -luser32

cp "$WV2_DLL" "$OUT/WebView2Loader.dll"
rm -rf "$OUT/web" && cp -r "$ROOT/web" "$OUT/web"
echo "built $OUT/LoLChampionRoulette.exe"
