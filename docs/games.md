# Playing the game a tune comes from (experimental, off)

With this feature the player shows PLAY GAME in the bar at the bottom when it knows a game of the tune's name. The tune stops, the game
runs in the place of the voices and the notes, or in the whole window, and closing it brings the tune back.

It is off. No release has it, and neither has chipplayer.dsys.org. The player ships neither games nor emulators.

## Turning it on

Desktop:

    cmake -B build-games -DCHIPPLAYER_GAMES=ON && cmake --build build-games
    CHIPPLAYER_GAMES=<folder with your games> CHIPPLAYER_CORES=<folder with *_libretro.so> build-games/chipplayer

Without both variables there are no games.

Browser:

    CHIPPLAYER_GAMES=ON packaging/web/build.sh        # in the container, as always

That makes `dist/web-games`. A normal build makes `dist/web`, which never has games in it, and that is the one to publish. The page then
wants `games.json`, a list such as `[{"title": "...", "system": "c64", "file": "..."}]` with `c64`, `nes` or `gb`, and an emulator for
each system: `game-c64.js` and `game-c64.wasm`, and so on. `packaging/web/games.sh` links them. Build libretro-fceumm,
gambatte-libretro and vice-libretro with `emmake make platform=emscripten STATIC_LINKING=0` first (VICE also `EMUTYPE=x64`), and put all
objects of each into one library.

## How

- `src/game/machine` runs an emulator that speaks libretro. On the desktop the game has its own thread, paced by the sound the card takes.
- `src/game/shelf` goes through the folder and finds a game by the tune's title or file name, on the machine the tune is for.
- `src/ui/games.cpp` has the desktop's frame, picture and keys. The button is drawn by the player, see `App::offer`; `App::stage` is the room for the game.
- `packaging/web/game.js`, `game-sound.js` and `game.css` do the same in a page. The emulator is only fetched when somebody wants to play.
  It works under the headers the tune server sends (isolation and Content-Security-Policy).
- `tools/try-game` measures an emulator; `tools/try-overlay` drives the whole thing without a window and takes pictures.

## Keys in the browser

KEYS sets them, and the buttons of a gamepad or joystick: one set for the C64, one for the consoles. The browser keeps them.

| C64 | Key |
| --- | --- |
| Joystick in port 2 | arrows, Ctrl |
| Joystick in port 1 | number pad: 8, 2, 4, 6 and 0 |
| RUN/STOP, RESTORE | Esc, Page Up |
| C=, CTRL, CLR/HOME | left Alt, Tab, Home |
| Cursor keys | none at first, as the arrows are the joystick |

SWAP JOY exchanges the joysticks. FAST hurries, without sound: C64 disks load as slowly as they did. Esc closes the game on the consoles; on
the C64 it is RUN/STOP, so there it is CLOSE.

## Measured (one PC, x86-64, freely licensed games)

| Machine | Emulator | Licence | Desktop, times real speed | Browser's download, gzip | In Chrome, per picture |
| --- | --- | --- | --- | --- | --- |
| Game Boy | Gambatte | GPL-2 | 196 | 0.23 MB | 0.3 ms of 16.7 |
| NES | FCEUmm / Nestopia | GPL-2 | 113 / 31 | 0.44 MB | 0.4 ms of 16.6 |
| C64 | VICE | GPL-2 | 40 | 0.84 MB | 0.8 ms of 20 |
| Mega Drive | BlastEm | GPL-3 | 20 | | |
| Super Nintendo | bsnes-mercury | GPL-3 | 12 | | |
| Amiga | PUAE | GPL-2 | 11 | | |

## Before anybody could ship it

- Games: only those whose licence allows it, or the visitor's own file, which stays in the browser.
- Snes9x, Genesis Plus GX, PicoDrive, FBNeo and MAME 2003 are "non-commercial", which does not go with the GPL. That leaves arcades without an emulator.
- VICE contains the C64's ROMs, which are not free. MEGA65's Open ROMs may replace them; not tried. The same goes for the Amiga's Kickstart.
- Emulators are GPL: a page that has them must say where their source is.

## Missing

Changing disks; choosing another version of a game; saving. On the desktop also: a setting for the folder, KEYS, FAST, gamepads, games in
ZIPs, and separate joysticks (both ports get the same). Not tried: Firefox, Safari, a real phone, a real gamepad.
