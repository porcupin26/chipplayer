#!/usr/bin/env bash
# Builds the app for iPhones and iPads on a Mac with Xcode: "simulator" makes build-ios-simulator/ChipPlayer.app, and
# "device" makes dist/ChipPlayer-<version>-ios-unsigned.ipa. Whoever installs that signs it first, see README.md.
set -euo pipefail
cd "$(dirname "$0")/../.."
what=${1:-simulator}
case $what in
  simulator) sdk=iphonesimulator arch=$(uname -m) ;;
  device) sdk=iphoneos arch=arm64 ;;
  *) echo "simulator or device?" >&2; exit 1 ;;
esac
out=build-ios-$what
cmake -G Ninja -B "$out" -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=$sdk -DCMAKE_OSX_ARCHITECTURES=$arch
cmake --build "$out"
app=$out/ChipPlayer.app
xcrun actool packaging/ios/Assets.xcassets --compile "$app" --platform $sdk --minimum-deployment-target 15.0 --target-device iphone --target-device ipad \
  --app-icon AppIcon --output-partial-info-plist "$out/icon.plist" > /dev/null
/usr/libexec/PlistBuddy -c "Merge $out/icon.plist" "$app/Info.plist"
plutil -lint "$app/Info.plist"
strip -x "$app/ChipPlayer"
if [ "$what" = simulator ]; then codesign --force --sign - "$app"; exit; fi
version=$(sed -n 's/^project(ChipPlayer VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
stage=$(mktemp -d)
mkdir -p "$stage/Payload" dist
cp -R "$app" "$stage/Payload/"
cp LICENSE THIRD-PARTY.md "$stage/Payload/ChipPlayer.app/"
rm -f "dist/ChipPlayer-$version-ios-unsigned.ipa"
(cd "$stage" && zip -qry - Payload) > "dist/ChipPlayer-$version-ios-unsigned.ipa"
