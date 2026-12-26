#!/usr/bin/env bash
# Runs build-ios-simulator/ChipPlayer.app on a simulated iPhone or iPad ("iPhone", "iPad"), or its tests ("tests"), and leaves pictures in dist/. For the build server.
set -euo pipefail
cd "$(dirname "$0")/../.."
app=build-ios-simulator/ChipPlayer.app
id=io.github.porcupin26.chipplayer
tune=tunes/c64/Commando.sid
mkdir -p dist
device() { xcrun simctl list devices available -j | python3 -c "
import json, sys
all = [d for r, ds in sorted(json.load(sys.stdin)['devices'].items()) if 'iOS' in r for d in ds if d['name'].startswith('$1')]
print(all[-1]['udid'])"; }
kind=${1:-iPhone}; [ "$kind" != tests ] || kind=iPhone
d=$(device "$kind")
xcrun simctl bootstatus "$d" -b > /dev/null
if [ "$1" = tests ]; then ctest --test-dir build-ios-simulator -j 4 --output-on-failure --timeout 1500; exit; fi
xcrun simctl install "$d" "$app"
shot() { xcrun simctl io "$d" screenshot "dist/$kind-$1.png" 2> /dev/null; }
perl -e 'alarm 120; exec @ARGV' xcrun simctl launch --console-pty "$d" $id --check | tee "dist/$kind.log" || true
grep -q 'pictures' "dist/$kind.log"           # it has drawn something
xcrun simctl launch "$d" $id; sleep 15; shot 1-list
home=$(xcrun simctl get_app_container "$d" $id data)
cp "$tune" "$home/Documents/"
xcrun simctl terminate "$d" $id
xcrun simctl launch "$d" $id "Documents/$(basename "$tune")"; sleep 15; shot 2-playing
xcrun simctl launch "$d" com.apple.Preferences; sleep 15; shot 3-away
xcrun simctl launch "$d" $id; sleep 5; shot 4-back   # the tune should be some 20 seconds further
xcrun simctl spawn "$d" log show --last 3m --style compact --predicate 'process == "ChipPlayer"' > "dist/$kind-system.log" 2> /dev/null || true
xcrun simctl shutdown "$d"
ls "$HOME/Library/Logs/DiagnosticReports" 2> /dev/null | grep -i chipplayer && { cp "$HOME"/Library/Logs/DiagnosticReports/ChipPlayer* dist/; exit 1; } || true
