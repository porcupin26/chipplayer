# ChipPlayer

A player for the music of the Commodore 64 and the Amiga, for Linux, Windows, macOS and Android. It shows what the sound chip is doing while a tune plays: waveforms, envelopes, samples, registers, and the notes to come.

![A SID tune](docs/c64.png)

![An Amiga module](docs/amiga.png)

- **C64:** `.sid` tunes, also for two and three SIDs. An emulated C64 runs the tune, and reSIDfp makes the sound.
- **Amiga:** ProTracker, TFMX, Future Composer, SoundMon, JamCracker, AHX, David Whittaker, Jochen Hippel and many more. The original replayers run on an emulated Amiga.
- **Trackers on the PC:** XM, S3M, IT, MPTM, MED and others.

It shares its engines and its look with the instruments [SidReaper](https://github.com/porcupin26/SidReaper) and [PaulaReaper](https://github.com/porcupin26/PaulaReaper).

## Install

Get the file for your system from the [releases](https://github.com/porcupin26/chipplayer/releases).

| System | File | |
| --- | --- | --- |
| Linux | `.AppImage`, `.deb`, `.rpm` or `.tar.gz` | x86_64 and aarch64, glibc 2.35 or newer. Tune servers need `libcurl`, which most systems have. |
| Windows 10 and 11 | `windows-x64.zip` | Unpack and start `ChipPlayer.exe`. |
| macOS 11 and newer | `macos-universal.dmg` | The app is not notarized. After the first try to open it, allow it under System Settings, Privacy & Security. |
| Android 7 and newer | `android.apk` | Allow your browser or file manager to install apps. |

On Linux, `apt install chipplayer` and `dnf install chipplayer` work too, once you have added [repo.dsys.org](https://repo.dsys.org).

## Play tunes

**Bundled tunes** has 107 well-known ones, from *Commando*, *International Karate +* and *The Last Ninja* on the C64 to *Turrican II*, *Shadow of the Beast* and *Space Debris* on the Amiga. They belong to their composers and publishers, not to this project: see [tunes/README.md](tunes/README.md). For more, there are the [High Voltage SID Collection](https://www.hvsc.c64.org) and [Modland](https://modland.com).

**LOCAL** lists the tunes in a folder. Click one to play it; the ones below it follow. On a computer you can also drop files on the window, press **OPEN...**, or name them on the command line. On Android, **ADD FILES** copies tunes into the player.

Some formats keep their samples in a second file, such as `mdat.title` and `smpl.title`. Keep both in one folder. On Android, add both.

**SERVER** lists tunes from a server. Enter its address, and a token if it wants one. Any server that follows the [API](docs/server-api.md) will do; there is an [OpenAPI description](docs/openapi.yaml) as well. The token is kept as plain text in the player's settings file.

**INFO** shows what is known about the tune, and the names of its samples, where many musicians left a message.

### Good to know

- Most SID tunes never end, so they play for three minutes and fade out. Set another length under **INFO**. A server can give the real one.
- Click a voice's **ON** button, or on a phone the voice itself, to switch it off.
- Drag the notes, or use the line below them, to move through the tune.
- **CHIP** plays a tune on the other SID model. **MACHINE** selects the Amiga's output filter, and **WIDTH** how far left and right are apart.
- Files packed with ZIP, gzip, LHA or PowerPacker open directly.

| Key | |
| --- | --- |
| Space | play or pause |
| Left, Right | five seconds back or on |
| Up, Down | volume |
| N, P | next or previous tune |
| Ctrl+O | open files |

## Build

You need a C++20 compiler, CMake 3.22 and Ninja. MSVC does not work, because UADE needs GCC or Clang.

```bash
git clone --recurse-submodules --shallow-submodules https://github.com/porcupin26/chipplayer
cd chipplayer
cmake -G Ninja -B build && cmake --build build && ctest --test-dir build
```

- **Linux:** `packaging/linux/Dockerfile` names the packages. To make the release files: `docker build -t chipplayer-linux packaging/linux && docker run --rm -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD:/src" -w /src chipplayer-linux bash packaging/linux/build.sh`
- **Windows:** in an MSYS2 MINGW64 shell, or on Linux with `-DCMAKE_TOOLCHAIN_FILE=cmake/mingw.cmake`.
- **macOS:** add `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` for both processors, then `packaging/macos/pack.sh`.
- **Android:** `cd android && ./gradlew assembleRelease`, with JDK 21 and NDK 29.

### Samsung TV

There is a version for Samsung's TVs from 2020 on (Tizen 5.5), worked with the remote control. It has been tried on a Q70T only, and is not part of the releases. This makes an unsigned app in `dist/tizen/`:

```bash
docker build -t chipplayer-tizen packaging/tizen
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/src" -w /src chipplayer-tizen bash packaging/tizen/build.sh
```

Sign it with Samsung's Tizen tools and install it on a TV in developer mode. The TV is slow, so C64 tunes use a lighter SID there, which is slightly less exact.

Add `-DCHIPPLAYER_BUNDLE_TUNES=OFF` to leave out the bundled tunes.

GitHub Actions builds all but the TV app on every push, and publishes a release for every tag such as `v0.2.0`. The version is in `CMakeLists.txt`.

### Sign the Android app

Without a key, each APK carries a throwaway one, and Android will not install it over an earlier version. To sign releases, make a key once and keep it safe:

```bash
keytool -genkeypair -keystore release.keystore -alias chipplayer -keyalg RSA -keysize 4096 -validity 10000
base64 -w0 release.keystore | gh secret set ANDROID_KEYSTORE_BASE64
gh secret set ANDROID_KEYSTORE_PASSWORD
```

## Licence

GPL-2.0-or-later, because it contains libresidfp, libsidplayfp and UADE. The Amiga replayers inside have licences of their own. See `THIRD-PARTY.md`.
