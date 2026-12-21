#!/usr/bin/env bash
# Packs build/ChipPlayer.app into a disk image. The app is signed ad hoc, which Apple silicon asks for; it is not notarized.
set -euo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^project(ChipPlayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
stage=$(mktemp -d)
cp -R build/ChipPlayer.app "$stage/"
strip -x "$stage/ChipPlayer.app/Contents/MacOS/ChipPlayer"
codesign --force --sign - "$stage/ChipPlayer.app"
codesign --verify --strict "$stage/ChipPlayer.app"
lipo -archs "$stage/ChipPlayer.app/Contents/MacOS/ChipPlayer"
cp README.md LICENSE THIRD-PARTY.md "$stage/"
ln -s /Applications "$stage/Applications"
mkdir -p dist
hdiutil create -volname ChipPlayer -srcfolder "$stage" -ov -format UDZO "dist/ChipPlayer-$version-macos-universal.dmg"
