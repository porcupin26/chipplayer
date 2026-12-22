#!/usr/bin/env bash
# Builds, tests and packs the Linux version into dist/: an AppImage, a .deb, an .rpm and a .tar.gz.
# Runs in the container of packaging/linux/Dockerfile.
set -euo pipefail
cd "$(dirname "$0")/../.."
build=${BUILD_DIR:-build-linux} arch=$(uname -m)
version=$(sed -n 's/^project(ChipPlayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
name=ChipPlayer-$version-linux-$arch
mkdir -p dist

cmake -G Ninja -B "$build" -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc"
cmake --build "$build"
ctest --test-dir "$build" --output-on-failure --timeout 300 -j 3

rm -f "$build"/*.deb "$build"/*.rpm
(cd "$build" && cpack -G DEB && cpack -G RPM && cpack -G TGZ)
mv "$build"/*.deb "$build"/*.rpm "$build/$name.tar.gz" dist/

# The tool and the runtime are pinned, so a release does not change with somebody else's.
case $arch in
  x86_64) tool=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 runtime=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d ;;
  aarch64) tool=f0837e7448a0c1e4e650a93bb3e85802546e60654ef287576f46c71c126a9158 runtime=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444 ;;
  *) echo "No AppImage for $arch"; exit 0 ;;
esac
get() { [ -f "$build/$1" ] || curl -fsSL --retry 3 -o "$build/$1" "$2"; echo "$3  $build/$1" | sha256sum -c -; }
get appimagetool "https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-$arch.AppImage" "$tool"
get runtime "https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-$arch" "$runtime"
chmod +x "$build/appimagetool"
rm -rf "$build/AppDir"
DESTDIR="$PWD/$build/AppDir" cmake --install "$build"
ln -s usr/bin/chipplayer "$build/AppDir/AppRun"
cp packaging/linux/chipplayer.desktop "$build/AppDir/"
cp packaging/icon.png "$build/AppDir/chipplayer.png"
ARCH=$arch "$build/appimagetool" --appimage-extract-and-run --runtime-file "$build/runtime" "$build/AppDir" "dist/$name.AppImage"
ls -l dist
