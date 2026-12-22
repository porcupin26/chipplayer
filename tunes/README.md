# Bundled tunes

These files are built into the player and appear under **Bundled tunes**. The C64 tunes come from the [High Voltage SID Collection](https://www.hvsc.c64.org), as do their lengths, and the modules from [Modland](https://modland.com). Both gather this music and share it free of charge. `index.tsv` names the composer of each.

The music belongs to its composers and publishers. It is **not** covered by ChipPlayer's GPL licence, and neither archive can give permission on their behalf. If you hold the rights to a tune and want it gone, please [open an issue](https://github.com/porcupin26/chipplayer/issues).

To build the player without them, add `-DCHIPPLAYER_BUNDLE_TUNES=OFF`.

`index.tsv` has a line for each tune, with tabs between: file, title, composer, the song to begin with (0 is the file's own choice), the length of each song in seconds where it is known, and a second file it needs.
