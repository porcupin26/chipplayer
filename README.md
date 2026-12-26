# ChipPlayer

A player for the music of the Commodore 64, the Amiga, arcade machines and consoles, for Linux, Windows, macOS and Android. It shows what the sound chip is doing while a tune plays: waveforms, envelopes, samples, registers, and the notes to come.

![A SID tune](docs/c64.png)

![An Amiga module](docs/amiga.png)

![An arcade tune](docs/arcade.png)

- **C64:** `.sid` tunes, also for two and three SIDs. An emulated C64 runs the tune, and reSIDfp makes the sound.
- **Amiga:** ProTracker, TFMX, Future Composer, SoundMon, JamCracker, AHX, David Whittaker, Jochen Hippel and many more. The original replayers run on an emulated Amiga.
- **Arcades, consoles and computers:** `.vgm` and `.vgz` files of the Mega Drive with its CD and 32X, Master System, NES, Game Boy, Virtual Boy, PC Engine, Neo Geo, MSX, PC-88 and PC-98, Sharp X1 and X68000, Atari, ZX Spectrum 128, Apple IIgs, AdLib and Sound Blaster, and of arcade machines from Capcom, Data East, Irem, Konami, Namco, Sega, Seta, Taito and others. It knows these chips:
  - FM: YM2151, YM2203, YM2413, YM2608, YM2610, YM2612, YM3526, YM3812, YMF262, YMF271 and Y8950
  - tones: SN76489, AY-3-8910 and YM2149, NES and its disk system, Game Boy, WonderSwan, HuC6280, VSU, SAA1099, Pokey and Konami's SCC
  - samples: QSound, C352, C140, C219, Sega PCM, MultiPCM, RF5C68 and RF5C164, PWM, OKI M6258 and M6295, uPD7759, YMZ280B, K053260, K054539, X1-010, GA20 and ES5503

  Other chips in a file stay silent; **INFO** names them. The drums inside the YM2608 belong to Yamaha, so the player has six of its own, which sound similar. QSound plays in ordinary stereo, without the filters that move a sound around the head: their tables belong to Capcom.
- **NES, Game Boy, PC Engine, MSX, Master System, Game Gear and ColecoVision:** `.nsf`, `.gbs`, `.hes`, `.kss` and `.sgc` files. These are programs, which run on the processor they were written for. The chips in the cartridges of the Famicom play too: VRC6, VRC7, MMC5, Namco 163, Sunsoft 5B and the disk system's.
- **Super Nintendo:** `.spc` files. The sound processor runs along while the tune plays, with echo and all.
- **Atari ST:** `.sndh` programs, which run on an emulated ST, with their SID voices, sync-buzzer and samples, also on the STE's sound channel; and `.ym` files.
- **Atari 8-bit:** `.sap` programs for one or two Pokeys, and the files of its trackers (`.rmt`, `.tmc`, `.tm2`, `.cmc`, `.mpt`, `.dlt` and others).
- **ZX Spectrum and Amstrad CPC:** `.ay` programs for the sound chip and for the beeper, the files of the trackers (`.pt1`, `.pt2`, `.pt3`, `.stc`, `.stp`, `.asc`, `.sqt`, `.psc`), also for two sound chips, and `.vtx` and `.psg` files.
- **PC-88, PC-98, Sharp X1 and FM Towns:** `.s98` files, which hold what a program wrote to the sound chips.
- **Sharp X68000:** `.mdx` files, with the samples in their `.pdx` files, which have to lie beside them. The eight voices of the YM2151 play as MXDRV has them play, with one voice for samples, or eight.
- **Trackers on the PC:** XM, S3M, IT, MPTM, MED and others.

**Play the game, too:** the player can start the game a tune comes from, if you have the game and an emulator for it. That works on Linux, Windows, macOS and Android. See [docs/games.md](docs/games.md).

It shares its engines and its look with the instruments [SidReaper](https://github.com/porcupin26/SidReaper) and [PaulaReaper](https://github.com/porcupin26/PaulaReaper).

**Try it in your browser: [chipplayer.dsys.org](https://chipplayer.dsys.org)**

Questions, ideas or a tune that sounds wrong? Join the [discussions](https://github.com/porcupin26/chipplayer/discussions).

## Install

Get the file for your system from the [releases](https://github.com/porcupin26/chipplayer/releases).

| System | File | |
| --- | --- | --- |
| Linux | `.AppImage`, `.deb`, `.rpm` or `.tar.gz` | x86_64 and aarch64, glibc 2.35 or newer. Tune servers need `libcurl`, which most systems have. |
| Windows 10 and 11 | `windows-x64.zip` | Unpack and start `ChipPlayer.exe`. |
| macOS 11 and newer | `macos-universal.dmg` | The app is not notarized. After the first try to open it, allow it under System Settings, Privacy & Security. |
| Samsung TV from 2020 | `samsung-tv.wgt` | See [Install on a Samsung TV](#install-on-a-samsung-tv). |
| Android 7 and newer | `android.apk` | Allow your browser or file manager to install apps. |

On Linux, `apt install chipplayer` and `dnf install chipplayer` work too, once you have added [repo.dsys.org](https://repo.dsys.org).

### Install on a Samsung TV

The TV app needs Tizen 5.5, which came with the models of 2020, or newer. **It has only been tried on a Q70T from 2020.** It is not in Samsung's store, so it is installed from a computer on the same network.

1. **Get the tool.** Install [Tizen Studio with CLI](https://developer.samsung.com/smarttv/develop/getting-started/setting-up-sdk/installing-tv-sdk.html) on the computer. You only need `sdb`, which is in its `tools` folder.
2. **Switch the TV to developer mode.** Open **Apps** on the TV and type `12345` on the remote or the number pad on the screen. Turn developer mode on and enter the IP address of your computer as the host PC. Then hold the power button until the TV restarts.
3. **Download** `ChipPlayer-…-samsung-tv.wgt` from the [releases](https://github.com/porcupin26/chipplayer/releases) and rename it to `ChipPlayer.wgt`.
4. **Install it.** Put your TV's address in the first line; it is in the TV's network settings.

   ```bash
   sdb connect 192.168.1.50
   sdb push ChipPlayer.wgt /home/owner/share/tmp/sdk_tools/tmp/
   sdb shell 0 vd_appinstall ChipPlay26 /home/owner/share/tmp/sdk_tools/tmp/ChipPlayer.wgt
   ```

   The last line should end with `install completed`.
5. **Open it** from **Apps** on the TV. To have it on the home row, hold OK on it there and choose **Add to Home**.

To update, install the new file in the same way. To remove it, use `sdb shell 0 vd_appuninstall ChipPlay26`.

If the TV refuses the connection, the host PC address in step 2 is not your computer's. If it refuses the app, it may want a certificate of your own, as newer models do: make one with Samsung's Certificate Manager, then [sign the app yourself](#samsung-tv-app).

On the remote, the arrows and OK move and select, Return goes back, and the channel buttons change the tune. The TV is slow, so C64 tunes use a lighter SID there, which is slightly less exact.

## Play tunes

**Bundled tunes** has 107 well-known ones, from *Commando*, *International Karate +* and *The Last Ninja* on the C64 to *Turrican II*, *Shadow of the Beast* and *Space Debris* on the Amiga. They belong to their composers and publishers, not to this project: see [tunes/README.md](tunes/README.md). For more, there are the [High Voltage SID Collection](https://www.hvsc.c64.org) and [Modland](https://modland.com).

**LOCAL** lists the tunes in a folder. Click one to play it; the ones below it follow. On a computer you can also drop files on the window, press **OPEN...**, or name them on the command line. On Android, **ADD FILES** copies tunes into the player.

Some formats keep their samples in a second file, such as `mdat.title` and `smpl.title`. Keep both in one folder. On Android, add both.

**SERVER** lists tunes from a server. The address of `chipplayer.dsys.org` is typed in already: press **CONNECT** to browse and search the whole High Voltage SID Collection, a large collection of Amiga music, and tunes of arcade machines, consoles and computers. Below the search field, **TITLE** and **COMPOSER** turn on and off where a search looks (everywhere when none is on), and **FORMAT** opens a list in which you tick one or more formats. It needs no token. The player does not contact it before that. With each request it tells the server its version and the system it runs on. Press a composer's name in a list, or under **INFO**, for everything by them; `..` leads back. You can enter another address instead, and a token if that server wants one. Any server that follows the [API](docs/server-api.md) will do; there is an [OpenAPI description](docs/openapi.yaml) as well. The token is kept as plain text in the player's settings file.

**STATS** shows what is played most: the tunes, composers and machines of the last 24 hours, 7 or 30 days or of all time, and those on the rise. **MINE** is your own list, which stays on your device. **SURPRISE ME** plays any tune of the server. For this the player tells the server when you have listened to one of its tunes for 30 seconds, or to nearly all of a shorter one. The server keeps the tune and the hour for it, not who it was. Your own files are never reported, and **Count my plays in STATS** under **INFO** switches it off.

**INFO** shows what is known about the tune, and the names of its samples, where many musicians left a message.

### In the car

The Android app works with **Android Auto**, and in cars with Android built in. There you find the tunes you played last, the bundled ones, your own, and the server's. You can search, or say "play Commando on ChipPlayer". Play, pause, next and previous also work from the steering wheel, a headset, a watch and the lock screen, and the music pauses for a call and goes on afterwards.

Android Auto hides apps that do not come from Google Play until you allow them, once: in Android Auto's settings on the phone, tap **Version** at the bottom, then its number ten times, to become a developer. Then open the menu at the top right, **Developer settings**, and turn on **Unknown sources**. After that ChipPlayer is under **Customize launcher**.

**While the car is parked**, Android Auto can show the whole player with its moving waveforms and notes, and you can touch it there. For that, install **ChipPlayer Screen** (`ChipPlayer-Screen-…-android.apk`) beside ChipPlayer, on Android 15 or newer, and start it on the car's display. It shows what ChipPlayer plays, and the phone gets the player back when you drive on or leave it; the music does not stop. It is an app of its own because Android Auto gives a parked car's display to games only, so this small one says that it is a game. Not every car or version of Android Auto may offer it.

### Good to know

- Most SID tunes never end, so they play for three minutes and fade out. Set another length under **INFO**. A server can give the real one.
- Many songs hold several tunes. They play one after the other, and then comes the next song. Those shorter than ten seconds, mostly sound effects, are left out, but you can choose them, and **Skip tunes under 10 seconds** under **INFO** switches that off. **TUNE** shows which one plays and how many there are, and its arrows change it. **REPEAT TUNE** plays the one tune again and again, **REPEAT SONG** all tunes of the song. The car and the notification have the same buttons.
- **M** mutes a voice, and **S** plays it solo, as on a mixer: while any voices are solo, only those are heard.
- Drag the notes, or use the line below them, to move through the tune.
- **CHIP** plays a tune on the other SID model. **MACHINE** selects the Amiga's output filter.
- **STEREO**, for C64 tunes, works as in SidReaper. **DUAL SID** plays the tune on two chips, one on each side. **DETUNE**, **PULSE** and **CUTOFF** set how far they differ, **WIDTH** how far they are apart, and **L C R** on each voice where it plays. A tune written for two or three SIDs is in stereo already.
- For Amiga modules, **WIDTH** sets how far left and right are apart. With four voices you can also drag each voice's **PAN**.
- On a phone, **DUAL SID** and the place of each voice are on the player's screen as well, and **MORE** leads to the rest. On a phone or a TV, all stereo settings are under **INFO**, **STEREO...**. **PAN AS IN TUNE** there undoes your own panning.
- A `.vgm` tune that repeats is played twice and fades out.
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
- **iPhone and iPad** (a first version, on the branch `ios`): on a Mac with Xcode, `packaging/ios/build.sh simulator` or `packaging/ios/build.sh device`. The second makes an `.ipa` without a signature, so sign it with your own Apple account before you install it.

### Samsung TV app

This makes the app in `dist/tizen/`, without a signature:

```bash
docker build -t chipplayer-tizen packaging/tizen
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/src" -w /src chipplayer-tizen bash packaging/tizen/build.sh
```

To sign it, make a certificate and a profile once with Tizen Studio's command line tools, then pack the folder. Give full paths, and choose your own password:

```bash
tizen certificate -a ChipPlayer -p PASSWORD -f chipplayer
tizen security-profiles add -n ChipPlayer -a ~/tizen-studio-data/keystore/author/chipplayer.p12 -p PASSWORD
tizen package -t wgt -s ChipPlayer -o "$PWD/dist" -- "$PWD/dist/tizen"
```

Add `-DCHIPPLAYER_BUNDLE_TUNES=OFF` to leave out the bundled tunes.

GitHub Actions builds all but the TV app on every push, and publishes a release for every tag such as `v0.15.0`. The version is in `CMakeLists.txt`.

### Website

The player also runs in current browsers. `packaging/web/build.sh` makes the page in `dist/web/`, in the same container as the TV app. A server has to send it with the headers `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`, because the player uses threads. `@BASE@` in `index.html` stands for the address of the other files.

### Sign the Android app

Without a key, each APK carries a throwaway one, and Android will not install it over an earlier version. To sign releases, make a key once and keep it safe:

```bash
keytool -genkeypair -keystore release.keystore -alias chipplayer -keyalg RSA -keysize 4096 -validity 10000
base64 -w0 release.keystore | gh secret set ANDROID_KEYSTORE_BASE64
gh secret set ANDROID_KEYSTORE_PASSWORD
```

## Licence

GPL-2.0-or-later, because it contains libresidfp, libsidplayfp and UADE. The Amiga replayers inside have licences of their own. See `THIRD-PARTY.md`.
