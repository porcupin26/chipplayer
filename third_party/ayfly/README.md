The players for the trackers of the ZX Spectrum from [ayfly](https://github.com/l29ah/ayfly) (git c1ff6d5) by Andrew Deryabin,
under the GPL, version 2 or later: see `COPYING`. Only `players/*.h` are from there. `ayfly.h` and `players.cpp` are ChipPlayer's
own: they take the place of the rest, pass on what is written to the sound chip, and keep the players inside their memory.
In the players, pointers into the module have become `Bytes`, the tables of notes a `Table` that knows its
size, and what they keep is set to zero at first.
