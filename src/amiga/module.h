// Loads a module, plays it on an emulated Amiga or with a tracker's player, and records what it does to Paula.
#pragma once
#include "capture.h"
#include <string>
#include <vector>

namespace pr {

struct ModuleInfo {
    std::string title, format;
    std::string remark;       // what could not be taken over, if anything
    int songs = 1, song = 1, channels = voices;
    double rate = 50;         // ticks per second, as measured
    bool amiga = true;        // whole periods and Paula's four places
};

// The samples of a recording with their loops. A replayer starts a sample, and tells Paula right after what to
// repeat when it has run through. Both together are one sample here.
struct Slots {
    std::vector<Sample> slots;
    std::vector<int> ofEvent; // for every event of the recording that names a sample; -1 when it only sets the loop
};
Slots findSlots(const Recording&, const std::vector<uint32_t>& address);

struct ModuleAnalysis {
    ModuleInfo info;
    Recording recording;
    Slots slots;
    std::vector<uint32_t> ticks;                 // when each call of the replayer began, and the end
    std::vector<std::vector<VoiceFrame>> frames; // [channel][tick], with samples counted in `slots`
    std::vector<std::string> names;              // of its instruments or samples, often with a message in them
    bool ended = false;                          // the song came to its end, and the recording stops there
    std::string error;
};

// song counts from 1; 0 is the module's default. Returns false and sets `error` when nothing can be taken from the file.
// Files beside the module that it needs are added to it. A tracker's player is quick, so it may look for the end for longer.
bool analyseModule(ModuleFile&, int song, double seconds, double trackerSeconds, ModuleAnalysis&, Progress* = nullptr);

// A single sample: WAV, AIFF or the Amiga's own 8SVX
bool readSample(const ModuleFile&, Sample&);
}
