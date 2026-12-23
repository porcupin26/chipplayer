// A tune of either machine, run ahead of time: what it writes to its sound chip, and the notes that come out of it.
#pragma once
#include "amiga/module.h"
#include "arcade/board.h"
#include "core/progress.h"
#include "sid/tune.h"
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace player {

enum class Machine { C64, Amiga, Arcade };

// A tune as it was found. Files that belong to it are in `others`, or lie beside it in `folder`.
struct Source {
    std::string name;
    std::vector<uint8_t> data;
    std::map<std::string, std::vector<uint8_t>> others; // by lower-case name
    std::filesystem::path folder;
    std::vector<double> lengths;                        // seconds for each song in it, when somebody knows them
    std::string title, author;                          // for files that do not say
    int song = 0;                                       // where to begin; 0 is the tune's own choice
};

struct Note { float start, end, pitch, level; bool noise; }; // seconds, MIDI note, 0..1
struct Channel {
    std::vector<Note> notes;
    float low = 127, high = 0, longest = 0;
};

struct Song {
    Machine machine = Machine::C64;
    std::string title, author, released, format, remark;
    std::vector<std::string> names;    // of the samples in a module
    int songs = 1, song = 1;
    double rate = 50;                  // calls of the play routine per second
    double length = 0;                 // seconds until it stops, with the fade
    double recorded = 0;               // seconds that can be played now
    bool ended = false;                // it ends by itself, so there is no fade
    bool complete = false;             // false: the rest is still on its way
    std::vector<Channel> channels;
    sr::TuneAnalysis sid;
    pr::ModuleAnalysis module;
    ar::Recording arcade;
};
constexpr double fadeSeconds = 3;

struct LoadOptions {
    int song = 0;                      // from 1; 0 is the tune's own choice
    double seconds = 0;                // run only this much; 0 runs all of it
    double endless = 180;              // how long to play a tune that never ends
    double every = 0;                  // for slow machines: hands over a SID tune in parts of this many seconds
    std::function<void(std::shared_ptr<Song>)> partial;
};
// Returns a message when it cannot be played, and an empty text when all is well.
std::string loadSong(const Source&, const LoadOptions&, Song&, core::Progress* = nullptr);
}
