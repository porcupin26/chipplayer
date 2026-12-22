#!/usr/bin/env bash
# Builds the player for browsers into dist/web/. Runs in the container of packaging/tizen/Dockerfile.
# The page has to come with the headers that allow threads: Cross-Origin-Opener-Policy: same-origin and
# Cross-Origin-Embedder-Policy: require-corp. chipplayer.dsys.org sends them.
set -euo pipefail
cd "$(dirname "$0")/../.."
export HOME=/tmp
here=packaging/web out=dist/web
flags="-pthread -fexceptions -sSUPPORT_LONGJMP=emscripten"
emcmake cmake -G Ninja -B build-web -DCHIPPLAYER_TESTS=OFF -DCHIPPLAYER_APP=ON -DCHIPPLAYER_LIGHT_SID=OFF -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" > /dev/null
ninja -C build-web chipplayer
rm -rf "$out" && mkdir -p "$out"
cp build-web/chipplayer.{js,worker.js,wasm} "$here"/{index.html,player.css,player.js,sound.js} "$out/"
cp packaging/icon.png "$out/"
sed -n 's/^project(ChipPlayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt > "$out/version"
ls -l "$out"
