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
found = [d for r, ds in sorted(json.load(sys.stdin)['devices'].items()) if 'iOS' in r for d in ds if d['name'].startswith('$1')]
new = [d for d in found if d['name'].startswith('iPhone 16')]
print((new or found)[-1]['udid'])"; }
kind=${1:-iPhone}; [ "$kind" != tests ] || kind=iPhone
d=$(device "$kind")
xcrun simctl bootstatus "$d" -b > /dev/null
if [ "$1" = tests ]; then ctest --test-dir build-ios-simulator -j 2 --output-on-failure --timeout 1500; exit; fi
xcrun simctl install "$d" "$app"
shot() { xcrun simctl io "$d" screenshot "dist/$kind-$1.png" 2> /dev/null; }
seen() {                                         # these machines are slow: waits until there is more than an empty screen, and a little longer
  for _ in $(seq 30); do sleep 3; shot "$1"; [ "$(stat -f %z "dist/$kind-$1.png")" -lt 120000 ] || { sleep 4; shot "$1"; return; }; done
  echo "$1: nothing to see" >&2; return 1
}
start() { xcrun simctl terminate "$d" $id 2> /dev/null || true; xcrun simctl launch "$d" $id "$@"; }
perl -e 'alarm 120; exec @ARGV' xcrun simctl launch --console-pty "$d" $id --check | tee "dist/$kind.log" || true
grep -q 'pictures' "dist/$kind.log"           # it has drawn something
start; seen 1-list
home=$(xcrun simctl get_app_container "$d" $id data)
cp "$tune" "$home/Documents/"
tune=Documents/$(basename "$tune")
start --show=server; seen 2-server
export SIMCTL_CHILD_SDL_ORIENTATIONS=LandscapeLeft
start "$tune"; seen 3-sideways-list
start "$tune" --show=player; seen 4-sideways-player
unset SIMCTL_CHILD_SDL_ORIENTATIONS
start "$tune" --show=player; seen 5-player
xcrun simctl launch "$d" com.apple.Preferences; sleep 15; shot 6-away
xcrun simctl launch "$d" $id; sleep 5; shot 7-back   # the tune has gone on meanwhile
xcrun simctl spawn "$d" log show --last 10m --style compact --predicate 'process == "ChipPlayer"' > "dist/$kind-system.log" 2> /dev/null || true
xcrun simctl shutdown "$d"
ls "$HOME/Library/Logs/DiagnosticReports" 2> /dev/null | grep -i chipplayer && { cp "$HOME"/Library/Logs/DiagnosticReports/ChipPlayer* dist/; exit 1; } || true
