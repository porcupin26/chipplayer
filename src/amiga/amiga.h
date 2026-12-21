// Plays a module with its original replayer on an emulated Amiga, and records what that does to Paula.
#pragma once
#include "modulefile.h"
#include "recording.h"
#include <string>
#include <vector>

namespace pr {

struct AmigaPlayer {
    std::string name;                  // empty: no replayer knows the file
    std::string kind;                  // the format's short name, as in mod.title
    bool byContent = false;            // not only by the file's name
    bool speedHack = false, ignoreCheck = false, noSongEnd = false;
    std::vector<std::string> options;
};
AmigaPlayer findAmigaPlayer(ModuleFile&);
int amigaPlayerCount();
std::vector<AmigaPlayer> allAmigaPlayers();
std::vector<AmigaPlayer> amigaPlayersLike(const AmigaPlayer&); // others to try when it refuses a file
std::vector<std::string> amigaPrefixes(); // the names modules for these replayers go by

struct AmigaRun {
    Recording recording;
    std::vector<uint32_t> address;     // of each sample in the chip memory
    std::string player, format, title; // in the replayer's words
    int firstSong = 0, lastSong = 0, song = 0;
    bool ended = false;                // the song came to its end, and the recording stops there
    std::string error;
    std::vector<std::string> missing;  // files it asked for that are not there
    // UADE's own sound, for comparison: 44.1 kHz stereo without any filter
    bool wantSound = false;
    std::vector<float> sound;
};
// song counts from 0; below zero takes the replayer's choice. False when it plays nothing.
bool runAmiga(ModuleFile&, const AmigaPlayer&, int song, double seconds, AmigaRun&, Progress* = nullptr);
}
