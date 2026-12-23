// A machine's sound chips, each fed with the writes of a recording and brought to the rate of the sound card.
#pragma once
#include "arcade/voices.h"
#include <memory>
#include <vector>

namespace ar {

double evenGain(const Recording&);      // brings it to about the loudness of the other machines

class Line;                             // one chip on its way to the output

// Channels count the voices of the first chip, then those of the next.
class Board {
public:
    Board();
    ~Board();
    void prepare(double sampleRate) { rate = sampleRate; }
    void open(const Recording*);        // null: nothing. The recording has to outlive its use here.
    void extend(const Recording*, uint32_t tick); // goes on without a break in a longer one with the same beginning
    void seek(uint32_t tick);           // lets the last moments before it pass unheard
    void render(float* left, float* right, int samples); // adds to what is there
    void mute(int channel, bool on);

    int count() const;
    Voice voice(int channel) const;     // as it is now

private:
    std::vector<std::unique_ptr<Line>> lines;
    std::vector<bool> silent;
    const Recording* tune = nullptr;
    double rate = 48000;
    void passMutes();
};
}
