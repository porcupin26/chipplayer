// Plays a module with OpenMPT's player and tells what each of its voices does, tick by tick. libopenmpt's own interface
// gives only the finished sound. Written for PaulaReaper.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mpttap {

struct Voice {
    int channel = -1;         // below zero: nothing plays
    bool background = false;  // it rings on after a newer note
    bool restarted = false;   // the sample began, or jumped
    int instrument = -1, sample = -1, note = 0; // from 0; note 60 is C-5
    double volume = 0;        // 0..64
    double pan = 128;         // 0..256
    double rate = 0;          // samples per second
    double position = 0;      // where the tick begins, in samples
};
struct Sample {
    std::string name;
    std::vector<int16_t> data;
    int loopStart = 0, loopEnd = 0;
    bool loops = false, bothWays = false;
    double rate = 8363;       // at C-5
    int volume = 64;
};
struct Instrument {
    std::string name;
    int sample[128];          // for each note, below zero: none
    int note[128];            // the one that sounds
    int volume = 64;
    std::vector<std::pair<int, int>> envelope; // of the volume: tick and level 0..64
    int sustainStart = -1, sustainEnd = -1, loopStart = -1, loopEnd = -1; // points of it
    double fade = 0;          // ticks from the key going up to silence, 0: none
};
struct Arpeggio { int channel, first, second; };

class Module {
public:
    static std::unique_ptr<Module> open(const void* data, size_t size); // null when OpenMPT does not know it
    static bool knows(const void* data, size_t size, std::string& type);
    ~Module();
    std::string title, type;
    int channels = 0, songs = 1;
    bool amiga = false;       // made for Paula
    bool fm = false;          // some instruments need an FM chip
    bool synth = false;       // some run a program that changes their sound
    std::vector<Sample> samples;
    std::vector<Instrument> instruments;

    void start(int song);     // from 0
    // Plays the next tick. False at the end of the song.
    bool tick(std::vector<Voice>& voices, std::vector<Arpeggio>& arpeggios, double& seconds);

private:
    Module();
    struct Inside;
    std::unique_ptr<Inside> in;
};
}
