#!/usr/bin/env bash
# Builds the TV app into dist/tizen/, unsigned. Runs in the container of packaging/tizen/Dockerfile.
set -euo pipefail
cd "$(dirname "$0")/../.."
export HOME=/tmp
here=packaging/tizen out=dist/tizen tools=/emsdk/upstream/bin
flags="-pthread -fexceptions -sSUPPORT_LONGJMP=emscripten"
emcmake cmake -G Ninja -B build-tizen -DCHIPPLAYER_TESTS=OFF -DCHIPPLAYER_LIGHT_SID=ON -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" > /dev/null
ninja -C build-tizen chipplayer
rm -rf "$out" && mkdir -p "$out"
for f in chipplayer.js chipplayer.worker.js; do esbuild "build-tizen/$f" --target=chrome69 --minify-syntax --outfile="$out/$f" --log-level=error; done
"$tools/wasm-dis" build-tizen/chipplayer.wasm -o build-tizen/chipplayer.wat
python3 "$here/lower-wasm.py" build-tizen/chipplayer.wat build-tizen/lowered.wat "$out/chipplayer.data" "$out/chipplayer.js"
"$tools/wasm-as" build-tizen/lowered.wat -o "$out/chipplayer.wasm" --enable-threads
version=$(sed -n 's/^project(ChipPlayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
sed "s/@VERSION@/$version/" "$here/config.xml.in" > "$out/config.xml"
cp "$here"/{index.html,app.js,load.js} packaging/icon.png "$out/"
ls -l "$out"
