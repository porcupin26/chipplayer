// One emulated SID on its output stage, clocked by the host's sample rate.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace reSIDfp { class SID; }

namespace sr {

constexpr double palClock = 985248.444, ntscClock = 1022727.143;
constexpr int registerCount = 25, voices = 3;
// The bits of a voice's control register
enum : uint8_t { Gate = 1, Sync = 2, Ring = 4, Test = 8, Triangle = 16, Saw = 32, Pulse = 64, Noise = 128 };

struct ChipConfig {
    bool is8580 = false, ntsc = false, digiBoost = false, strongPS = false, filterOn = true;
    double curve6581 = .5, range6581 = .5, curve8580 = .5, leakage = 1, digi6581 = 1, dcBlock = 0;
    int caps = 1, combined = 1, noise = 5;
    bool operator==(const ChipConfig& o) const;
    double clock() const { return ntsc ? ntscClock : palClock; }
};

class Chip {
public:
    Chip();
    ~Chip();
    void prepare(double sampleRate, const ChipConfig&);
    void configure(const ChipConfig&);
    void settle(double seconds);            // lets the output coupling charge, without sound
    void reset();
    void follow(const Chip& other);         // becomes its twin, as if both had always run together
    void alignOscillator(int voice, const Chip& other);
    void write(int reg, uint8_t value);     // always reaches the chip
    bool update(int reg, uint8_t value) {   // true when it changed
        if (shadow[size_t(reg)] == value) return false;
        write(reg, value);
        return true;
    }
    uint8_t reg(int r) const { return shadow[size_t(r)]; }
    uint8_t envelope(int voice) const;
    uint8_t oscillator3() const;
    void extIn(float sample);               // -1..1
    void render(int16_t* out, int samples); // exactly this many samples
    int clock(unsigned cycles, int16_t* out); // this many cycles, returns the samples made
    const ChipConfig& config() const { return current; }

private:
    std::unique_ptr<reSIDfp::SID> sid;
    ChipConfig current;
    double rate = 0;
    std::array<uint8_t, registerCount> shadow{};
    void applyInput(float sample);
};

// The digital half of a SID, for programs that read voice 3 back ($D41B and $D41C).
class Readback {
public:
    Readback();
    ~Readback();
    void reset(uint8_t volume);
    void write(int reg, uint8_t value);
    uint8_t read(int reg);
    void run(unsigned cycles);

private:
    std::unique_ptr<reSIDfp::SID> sid;
};

// Builds the waveform tables of both chip models so that later model changes are quick.
void warmChipTables();
}
