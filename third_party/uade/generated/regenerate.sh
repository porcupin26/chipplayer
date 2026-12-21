#!/bin/sh
# Makes the 68k emulator's source with UADE's own generators. The result is the same on every system and is kept here,
# so that a cross build needs no native compiler.
set -eu
cd "$(dirname "$0")"
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
flags="-O1 -w -I$PWD/../src -I$PWD/../src/include -I$PWD/../src/frontends/include"
${CC:-cc} $flags -o "$work/build68k" ../src/build68k.c
"$work/build68k" < ../src/table68k > cpudefs.c
${CC:-cc} $flags -o "$work/gencpu" ../src/gencpu.c ../src/readcpu.c cpudefs.c ../src/missing.c
"$work/gencpu"
