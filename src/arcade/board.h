// A machine's sound chips, each fed with the writes of a recording and brought to the rate of the sound card.
// The YM2151 (OPM), eight voices of four operators, is emulated by ymfm; the chips that play samples by MAME's code.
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

class Line;                             // one chip on its way to the output

// Channels count the voices of the YM2151s first; each other chip is one more.
class Board {
public:
    Board();
    ~Board();
    void prepare(double sampleRate) { rate = sampleRate; }
    void open(const Recording*);        // null: nothing. The recording has to outlive its use here.
    void seek(uint32_t tick);           // lets the last moments before it pass unheard
    void render(float* left, float* right, int samples); // adds to what is there
    void mute(int channel, bool on);

    // Of the YM2151s
    const std::array<uint8_t, 256>& registers(int chip) const;
    float level(int chip, int voice, int op) const; // 0..1, of its envelope and volume
    bool keyed(int chip, int voice) const;
    int vibrato() const;                // depths of the first one's slow oscillator
    int tremolo() const;
    float loudness(int part) const;     // 0..1, how loud a chip is now

private:
    std::vector<std::unique_ptr<Line>> lines;
    std::vector<bool> silent;
    const Recording* tune = nullptr;
    double rate = 48000;
    void passMutes();
    const Line* opm(int chip) const;
};
}
