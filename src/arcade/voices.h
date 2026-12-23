// What a chip's voices are set to, read from its registers. The same for every chip, so that one screen can show them all.
#pragma once
#include "arcade/vgm.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace ar {

constexpr int maxOperators = 4;         // in the order of the signal

struct Voice {
    enum Shape : uint8_t { None, Fm, Pulse, Triangle, Noise, Wave, Sample };
    Shape shape = None;
    const char* name = "";              // "FM", "PSG"...
    uint8_t number = 0;                 // among those of that name, from 1
    bool on = false;                    // its key is down, or it makes a sound
    bool left = true, right = true;
    float pitch = 60;                   // MIDI note
    float level = 0;                    // 0..1, on a scale of decibels
    float duty = .5f;                   // of a pulse
    std::array<uint8_t, 32> wave{};     // one round of it, 0..31
    // FM
    uint8_t operators = 4, algorithm = 0, feedback = 0;
    struct Operator {
        float multiple = 1;             // of the voice's frequency
        uint8_t volume = 127;           // 0 is loudest, in steps of 3/4 dB
        float level = 0;                // 0..1, with the envelope
        uint8_t attack = 0, decay = 0, second = 0, sustain = 0, release = 0, scale = 0; // rates up to 31, the level in 3 dB, and how the pitch speeds it up
    };
    std::array<Operator, maxOperators> op{};
};

bool isCarrier(const Voice&, int op);   // heard itself, rather than bending another one
uint8_t bentBy(const Voice&, int op);   // bit n: by operator n

// Follows the writes to one chip.
class Reader {
public:
    static std::unique_ptr<Reader> of(const Recording&, const Part&); // never null
    virtual ~Reader() = default;
    virtual int count() const = 0;
    virtual void write(uint16_t reg, uint16_t value) = 0;
    virtual void load(const Memory&) {}
    virtual Voice voice(int) const = 0; // the levels without the envelopes of FM
    // True once after its key was struck.
    bool struck(int v) { return (hit >> v & 1) && ((hit &= ~(uint32_t(1) << v)), true); }
    virtual void pass(double /*seconds*/) {} // for the envelopes that a chip runs itself
protected:
    uint32_t hit = 0;
    void strike(int v) { hit |= uint32_t(1) << v; }
};
int voicesOf(const Part&);
inline double noteOf(double hz) { return hz > 0 ? std::clamp(69 + 12 * std::log2(hz / 440), -20., 160.) : 0; }
}
