// What each voice plays at every call of the replayer, recovered from a recording or told by a replayer.
#pragma once
#include "modulefile.h"
#include "recording.h"
#include <string>
#include <vector>

namespace pr {
struct VoiceFrame {
    int sample = -1;          // of the recording, below zero: silent
    float period = 0;         // colour clocks
    uint8_t volume = 0;
    bool trigger = false;     // a note starts here
    bool guessed = false;     // the waveform runs on here, so a trigger is guessed from the sound
    int16_t instrument = -1;  // when the replayer tells
};
struct Capture {
    Recording recording;
    std::vector<uint32_t> address;                // of each sample in chip memory; empty when they have none
    std::vector<uint32_t> ticks;                  // when each tick began, and the end
    std::vector<std::vector<VoiceFrame>> frames;  // [channel][tick]
    std::vector<std::string> names;               // of the instruments, when the replayer tells
    std::string title, format, error;
    double rate = 50;                             // ticks per second
    int songs = 1, song = 1;
    bool ended = false;
};

// AHX and HivelyTracker songs
bool isHively(const ModuleFile&);
bool runHively(const ModuleFile&, int song, double seconds, Capture&, Progress* = nullptr); // song counts from 1
}
