# Third-party code

| Part | Version | Licence | Used for |
| --- | --- | --- | --- |
| [SDL](https://github.com/libsdl-org/SDL) | 3.4.22, submodule | zlib | Windows, input, sound |
| [libresidfp](https://github.com/libsidplayfp/libresidfp) | 1.3.0, modified | GPL-2.0-or-later | The SID chip |
| [libsidplayfp](https://github.com/libsidplayfp/libsidplayfp) | 3.2.0, unmodified subset | GPL-2.0-or-later | The C64 that runs SID tunes |
| [UADE](https://gitlab.com/uade-music-player/uade) | git 5528658, modified subset | GPL-2.0-or-later; its sound core LGPL-2.1-or-later | The Amiga that runs the original replayers |
| Replayers in `third_party/uade/players` | as in UADE | various, see below | Playing the Amiga's own formats |
| [OpenMPT](https://github.com/OpenMPT/openmpt) | git dd31490, modified subset | BSD-3-Clause | Tracker modules |
| [libxmp](https://github.com/libxmp/libxmp) | 4.7.4 (git 5c63c2f), modified | MIT | Tracker modules that OpenMPT does not read, and packed files |
| [HivelyTracker's replayer](https://github.com/pete-gordon/hivelytracker) | git f393ca7, modified | BSD-3-Clause | AHX and HivelyTracker songs |
| [ymfm](https://github.com/aaronsgiles/ymfm) | git 7c14828, modified subset | BSD-3-Clause | Yamaha's FM chips |
| Chips from [MAME](https://github.com/mamedev/mame), as in [libvgm](https://github.com/ValleyBell/libvgm) | git faa326b, only the chips, modified | BSD-3-Clause; the NES, the VSU and the PWM GPL-2.0-or-later; each file names its authors | The other chips of arcade machines and consoles |
| The Atari ST of [AtariAudio](https://github.com/arnaud-carre/AtariAudio), with the 68000 of Musashi | git c05942f, only the machine, modified | MIT | Running SNDH tunes |
| [ASAP](https://asap.sourceforge.net) | git 466f966, modified | GPL-2.0-or-later | Running SAP tunes and those of Atari trackers |
| Players from [ayfly](https://github.com/l29ah/ayfly) | git c1ff6d5, only the trackers' players, modified | GPL-2.0-or-later | Tunes of the ZX Spectrum's trackers |
| The Super Nintendo's sound processor from [Game Music Emu](https://github.com/libgme/game-music-emu) | git 579fc3b, only that, modified | LGPL-2.1-or-later | SPC tunes |
| miniz, minimp3, stb_vorbis | as in OpenMPT | MIT, CC0, MIT or public domain | Compressed samples in modules |
| [stb_truetype](https://github.com/nothings/stb) | 1.28 | MIT or public domain | Text |
| [libretro.h](https://github.com/libretro/libretro-common) | as in RetroArch | MIT | How to speak with an emulator; only in builds with games, which no release is |
| [DejaVu fonts](https://dejavu-fonts.github.io) | subsets | Bitstream Vera licence | Text |

libresidfp, libsidplayfp, UADE, OpenMPT, libxmp and Hively are here as [SidReaper](https://github.com/porcupin26/SidReaper) and [PaulaReaper](https://github.com/porcupin26/PaulaReaper) use them, and so are parts of the player's own code. Changes are marked "SidReaper change", "PaulaReaper change" or "ChipPlayer change" in the source.

## In the Android app only

The AndroidX libraries `media` and `core`, with what they need, are fetched when it is built. They are by the Android Open Source Project, under the Apache License 2.0. That goes together with version 3 of the GPL, which ChipPlayer's "version 2 or later" allows, so the Android app as a whole is under version 3.

## The replayers

`third_party/uade/players` holds the Amiga programs that UADE ships. They come from many authors, some from commercial games, and UADE says of them: "Files under players/ directory are licensed with various different licenses and quite a many different copyright holders. See inside the player binaries for more details." They are built into the player. Keep that in mind before you pass it on.

`third_party/asap/asap.c` contains the players of several Atari trackers, by Marcin Lewandowski, Radek Sterba, Marek Konopka, David Spilka and Jerzy Kut, as ASAP ships them.

## The tunes

The files in `tunes/` belong to their composers and publishers and are not covered by the GPL. See `tunes/README.md`.

Amiga is a trademark of its respective owner. ChipPlayer has no connection with it, nor with Commodore.
