# Playing the game a tune comes from

The player shows PLAY GAME in the bar at the bottom when you have a game of the tune's name. The tune stops, the game runs in the place
of the voices and the notes, or in the whole window, and closing it brings the tune back.

It is in the apps for Linux, Windows, macOS and Android. It is off on Samsung's TVs and on chipplayer.dsys.org.
The player brings neither games nor emulators.

## What you need

**On Android** add both with ADD FILES: the games, and the emulators from the table below. They may be in ZIP files. Emulators for
Android are on RetroArch's [build server](https://buildbot.libretro.com/nightly/android/latest/arm64-v8a/), as `..._libretro_android.so.zip`.

**On a computer** you need a folder `games` with your games, and emulators, both in the player's own folder:

| System | The player's own folder |
| --- | --- |
| Linux | `~/.local/share/chipplayer` |
| Windows | `%APPDATA%\chipplayer` |
| macOS | `~/Library/Application Support/chipplayer` |

The emulators are RetroArch's cores. If you have RetroArch on your computer, download them there and the player finds them. Otherwise put them into a
folder `emulators` beside `games`. It looks for these:

| Tunes | Core | Games |
| --- | --- | --- |
| C64 | `vice_x64_libretro` | `.prg .d64 .t64 .crt .tap .g64` |
| Amiga | `puae_libretro` | `.adf .ipf .hdf` |
| NES | `nestopia_libretro` | `.nes` |
| Game Boy | `gambatte_libretro` | `.gb .gbc` |
| Super Nintendo | `bsnes_mercury_balanced_libretro` | `.sfc .smc` |
| Mega Drive | `blastem_libretro` | `.md .gen .smd` |
| ZX Spectrum | `fuse_libretro` | `.tzx .z80 .sna` |
| Atari 8-bit | `atari800_libretro` | `.atr .xex` |
| PC Engine | `mednafen_pce_fast_libretro` | `.pce` |

`CHIPPLAYER_GAMES` and `CHIPPLAYER_CORES` in the environment name other folders. Firmware that an emulator wants goes into `firmware`
beside `games`. The game's file has to have the tune's name; what stands in brackets does not matter.

## Building

`-DCHIPPLAYER_GAMES=OFF` leaves it out of a desktop build.

`packaging/web/build.sh` makes two pages: `dist/web` without games, which is the one for chipplayer.dsys.org, and `dist/web-games`. The
latter wants `games.json`, a list such as `[{"title": "...", "system": "c64", "file": "..."}]` with `c64`, `nes` or `gb`, and an
emulator for each system: `game-c64.js` and `game-c64.wasm`, and so on. `packaging/web/games.sh` links them. Build libretro-fceumm,
gambatte-libretro and vice-libretro with `emmake make platform=emscripten STATIC_LINKING=0` first (VICE also `EMUTYPE=x64`), and put all
objects of each into one library.

## How

- `src/game/machine` runs an emulator that speaks libretro. On the desktop the game has its own thread, paced by the sound the card takes.
- `src/game/controls` knows which keys, gamepad buttons and fingers hold what.
- `src/game/shelf` goes through the folder and finds a game by the tune's title or file name, on the machine the tune is for.
- `src/ui/games.cpp` has the apps' frame, picture, KEYS and the controls on a phone's screen. The button is drawn by the player, see `App::offer`; `App::stage` is the room for the game.
- `packaging/web/game.js`, `game-sound.js` and `game.css` do the same in a page. The emulator is only fetched when somebody wants to play.
  It works under the headers the tune server sends (isolation and Content-Security-Policy).
- `tools/try-game` measures an emulator; `tools/try-overlay` drives the whole thing without a window and takes pictures.

## Keys

KEYS shows and sets them, and the buttons of a gamepad or joystick: one set for computers, one for the consoles.
The first gamepad is joystick 2 or player 1, the second one the other. On a phone's screen there are a stick, buttons and the C64's most
wanted keys; ABC opens the phone's keyboard.

| C64 | Key |
| --- | --- |
| Joystick in port 2 | arrows, Ctrl |
| Joystick in port 1 | number pad: 8, 2, 4, 6 and 0 |
| RUN/STOP, RESTORE | Esc, Page Up |
| C=, CTRL, CLR/HOME | left Alt, Tab, Home |
| Cursor keys | none at first, as the arrows are the joystick |

SWAP JOY exchanges the joysticks. FAST hurries, without sound: C64 disks load as slowly as they did. Esc closes the game on the consoles; on
the C64 it is RUN/STOP, so there it is CLOSE.

## Disks

Put all disks of a game into the folder, named alike: `Game (Disk 1).adf`, `Game (Disk 2).adf`, or `(Side A)` and `(Side B)`. An Amiga gets
each in a drive of its own, up to four, so that most games need not ask. For the others DISK puts in the next one. Some games do not start
with more than one drive: KEYS has a switch for that, which the player remembers.

## The Amiga's mouse

On a computer it is your mouse, over the picture. On a phone, slide a finger over the picture to move the pointer and tap to click; L MOUSE
and R MOUSE hold the buttons.

## Measured (one PC, x86-64, freely licensed games)

| Machine | Emulator | Licence | Desktop, times real speed | Browser's download, gzip | In Chrome, per picture |
| --- | --- | --- | --- | --- | --- |
| Game Boy | Gambatte | GPL-2 | 196 | 0.23 MB | 0.3 ms of 16.7 |
| NES | FCEUmm / Nestopia | GPL-2 | 113 / 31 | 0.44 MB | 0.4 ms of 16.6 |
| C64 | VICE | GPL-2 | 40 | 0.84 MB | 0.8 ms of 20 |
| Mega Drive | BlastEm | GPL-3 | 20 | | |
| Super Nintendo | bsnes-mercury | GPL-3 | 12 | | |
| Amiga | PUAE | GPL-2 | 11 | | |

## Before a page could offer it, or the player bring its own

- Games: only those whose licence allows it, or the visitor's own file, which stays in the browser.
- Snes9x, Genesis Plus GX, PicoDrive, FBNeo and MAME 2003 are "non-commercial", which does not go with the GPL. That leaves arcades without an emulator.
- VICE contains the C64's ROMs, which are not free. MEGA65's Open ROMs may replace them; not tried. The same goes for the Amiga's Kickstart.
- Emulators are GPL: a page that has them must say where their source is.

## Missing

Choosing another version of a game; saving. On a computer also: a setting for the folder, and games in ZIPs. Not tried: Firefox, Safari, a real
phone, a real gamepad.
