// Reads tracker modules with OpenMPT or libxmp: their instruments as they are in the file, and a recording of what each voice plays.
#pragma once
#include "modulefile.h"
#include "recording.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace pr {

struct TrackerInstrument {
    std::string name;
    std::array<int16_t, 128> sample;      // for each MIDI note, below zero: none
    std::array<float, 128> transpose{};   // of the sample at that note, with its finetune
    std::array<uint8_t, 128> volume{};    // 0..64
    Lane<uint8_t> envelope;               // of the volume, 0..64, up to where it is held; empty without one
    double release = 0;                   // ticks until it is silent after the key goes up
    bool sustains = true;                 // goes on while the key is held
};
struct TrackerArpeggio { int instrument, first, second, uses; };

struct TrackerRun {
    Recording recording;
    std::vector<uint32_t> ticks;                 // when each began
    std::vector<std::vector<uint8_t>> notes;     // [tick][channel]: the note that starts there as MIDI number + 1, or 0
    std::vector<std::vector<uint8_t>> playing;   // [tick][channel]: instrument + 1, or 0
    std::vector<Sample> samples;                 // as Paula plays them, with their rates
    std::vector<TrackerInstrument> instruments;
    std::vector<TrackerArpeggio> arpeggios;
    std::string title, format;
    int channels = 4, songs = 1, song = 1;
    bool amiga = false;                          // whole periods, four fixed places
    bool synth = false;                          // some instruments are programs, not samples alone
    bool fm = false;                             // some instruments need an FM chip and stay silent
    bool ended = false;
    std::string error;
};
bool isTrackerModule(const ModuleFile&, std::string* format = nullptr);
// song counts from 1; 0 takes the first
bool runTracker(const ModuleFile&, int song, double seconds, TrackerRun&, Progress* = nullptr);

// The file inside an archive or a crunched one. False when there is nothing to unpack.
bool unpack(const std::vector<uint8_t>& data, std::vector<uint8_t>& out);
}
