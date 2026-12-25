#!/usr/bin/env bash
# Experimental: games.sh <name> <libretro library built with emcc> <out folder> - an emulator for game.js. In the container of packaging/tizen/Dockerfile.
set -euo pipefail
cd "$(dirname "$0")/../.."
em++ -std=c++17 -O3 -Wall -Wextra -Isrc src/game/machine.cpp src/game/web.cpp -Wl,--whole-archive "$2" -Wl,--no-whole-archive -o "$3/game-$1.js" \
  -sMODULARIZE -sEXPORT_NAME=ChipGame -sENVIRONMENT=web,worker,node -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=64MB -sSTACK_SIZE=2MB -sFORCE_FILESYSTEM \
  -sEXPORTED_RUNTIME_METHODS=FS,ccall,HEAPU8,HEAPF32 -sEXPORTED_FUNCTIONS=_malloc,_free -sUSE_ZLIB=0 -Wno-experimental
