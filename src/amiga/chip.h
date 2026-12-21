// Paula, the Amiga's sound chip, and the circuit between it and the sockets at the back.
//
// Each voice repeats one 8-bit sample for a period counted in colour clocks, then steps to the next. Its output is
// a staircase. The Output turns the steps of any number of chips into sound without aliasing, at the exact time of
// each, and then filters it as the computer does.
#pragma once
#include "recording.h"
#include <array>
#include <vector>

namespace pr {

class Output {
public:
    static constexpr int taps = 32, delay = taps / 2; // a step is centred this many samples after its time
    Output();
    void prepare(double sampleRate);
    void reset();
    void setModel(Model m) { model = m; }
    void setLed(bool on) { led = on; }
    bool isLed() const { return led; }
    double rate() const { return hz; }

    // `time` counts samples from the first one that read() has not returned yet.
    void step(double time, double left, double right);
    void read(float* left, float* right, int samples); // adds to what is there
    bool silent() const { return quiet; }
    static constexpr int longest = 4096;               // samples at a time

private:
    struct Side { double target = 0, level = 0, high = 0, low = 0, led1 = 0, led2 = 0; };
    double hz = 48000;
    Model model = Model::A500;
    bool led = false, quiet = true;
    int still = 0;                        // samples since the last step
    std::array<std::vector<float>, 2> ring;
    int at = 0;
    std::array<Side, 2> sides;
    double highBy = 0;                    // coefficients
    struct One { double b0 = 1, b1 = 0, a1 = 0; } rc[2];
    struct Two { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; } sallenKey;
};

class Paula {
public:
    void attach(Output* o) { output = o; }
    void setClock(double hz) { clock = hz; }
    void reset();                                        // all voices fall silent at once

    // The registers. Each change takes effect at the time run() has come to.
    void start(int voice, const Sample&, uint32_t from); // DMA on; the caller keeps the sample alive
    void next(int voice, const Sample&);
    void swap(int voice, const Sample&);                 // what happens when the memory changes under the chip
    // Whether a change of waveform takes place at once, as when a replayer calculates it anew, or waits for the end of
    // the pass. One that takes long, such as noise, would hold up what follows.
    static bool changesInPlace(const Sample& now, const Sample& next) {
        const auto wave = [](const Sample& s) { return !s.data.empty() && s.loopLength == s.data.size(); };
        return wave(now) && wave(next) && (now.data.size() == next.data.size() || now.data.size() > 512);
    }
    void stop(int voice);
    void setPeriod(int voice, double clocks);
    void setVolume(int voice, int volume);
    void setGains(int voice, double left, double right);
    void setAttach(int voice, int bits);

    void run(double samples);      // up to this time, counted like Output::step's
    void rewind(double samples);   // after Output::read

    bool active(int voice) const { return ports[size_t(voice)].data != nullptr; }
    bool uses(const Sample&) const;
    int volume(int voice) const { return ports[size_t(voice)].volume; }
    double period(int voice) const { return ports[size_t(voice)].period; }
    const Sample* sample(int voice) const { return ports[size_t(voice)].sample; }
    uint32_t position(int voice) const { return ports[size_t(voice)].position; }

private:
    struct Port {
        const Sample* sample = nullptr;    // the one playing
        const Sample* following = nullptr; // takes over at the end of this pass
        const int8_t* data = nullptr;      // null: nothing plays
        uint32_t position = 0, end = 0;
        double period = 428, due = 0;      // `due` is when the next sample comes
        int volume = 0, attach = 0;
        double left = .5, right = .5;
        int8_t level = 0;
        double outLeft = 0, outRight = 0;  // as the Output has it
    };
    std::array<Port, voices> ports;
    Output* output = nullptr;
    double clock = palClock, now = 0;

    void emit(Port&, double time);
    void advance(int voice);
    void modulate(int voice, double time);
    bool enter(Port&, const Sample&, uint32_t from);
};
}
