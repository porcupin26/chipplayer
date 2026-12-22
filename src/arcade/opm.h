// The YM2151 (OPM): eight voices of four operators each, in stereo. Emulated by ymfm.
#pragma once
#include "arcade/vgm.h"
#include <array>
#include <memory>
#include <vector>

namespace ar {

constexpr int operators = 4;            // in the order of the signal: M1, C1, M2, C2
int operatorRegister(int base, int op, int voice);
bool isCarrier(int algorithm, int op);  // heard itself, rather than bending another one
double opmPitch(const uint8_t* regs, int voice, double clock); // MIDI note of the lowest carrier

double evenGain(const Recording&);      // brings it to about the loudness of the other machines

// Plays the writes of a recording, to the sample.
class Board {
public:
    Board();
    ~Board();
    void prepare(double sampleRate) { rate = sampleRate; }
    void open(const Recording*);        // null: nothing. The recording has to outlive its use here.
    void seek(uint32_t tick);           // lets the last moments before it pass unheard
    void render(float* left, float* right, int samples); // adds to what is there
    void mute(int voice, bool on) { if (on) silent |= 1u << voice; else silent &= ~(1u << voice); }

    const std::array<uint8_t, 256>& registers(int chip) const { return regs[size_t(chip)]; }
    float level(int chip, int voice, int op) const; // 0..1, of its envelope and volume
    int vibrato() const { return depth[1]; } // of the first chip
    int tremolo() const { return depth[0]; }
    bool keyed(int chip, int voice) const { return keys[size_t(chip)][size_t(voice)] != 0; }

private:
    struct Chip;
    std::array<std::unique_ptr<Chip>, maxOpms> chips;
    std::array<std::array<uint8_t, 256>, maxOpms> regs{};
    std::array<std::array<uint8_t, opmVoices>, maxOpms> keys{};
    std::array<uint8_t, maxOpms> pressed{};  // voices whose key has moved since the chips last ran
    std::array<int, 2> depth{};
    const Recording* tune = nullptr;
    double rate = 48000, native = 62500;
    size_t next = 0;
    double sample = 0;                       // of the chips' own, since the beginning
    uint32_t silent = 0;
    void write(const Write&, bool quick);
    friend double evenGain(const Recording&);
    void clock();                            // one sample of the chips, into `made`
    void advance();                          // the next of them, into `history`
    std::vector<std::array<float, 2>> made;  // usually one; more when a key is struck twice in a moment
    size_t taken = 0;

    // From the chips' rate to that of the sound card
    static constexpr int taps = 32, phases = 256;
    std::vector<float> filter;
    double filterFor = 0;
    std::array<std::array<float, 2 * taps>, 2> history{};
    int head = 0;
    double phase = 0;
    void makeFilter();
};
}
