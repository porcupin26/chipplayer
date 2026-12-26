// The sound chips themselves: Yamaha's by ymfm, the AY-3-8910 by our own code, the others by MAME's.
#pragma once
#include "arcade/vgm.h"
#include <memory>

namespace ar {
class Chip {
public:
    static std::unique_ptr<Chip> of(const Part&);
    virtual ~Chip() = default;
    virtual void reset() = 0;
    virtual void write(uint16_t reg, uint16_t value) = 0; // hardly any chip takes more than 8 bits
    virtual void load(const Memory&) {}
    virtual void sample(int32_t& left, int32_t& right) = 0; // about 16 bits
    virtual void mute(uint32_t voices) = 0; // counted as in voices.h
    virtual int mustRun(uint16_t, uint16_t) { return 0; } // samples before this write, or an earlier one is lost
    virtual double fallen(int /*voice*/, int /*operator*/) const { return -1; } // decibels, of an FM envelope alone
    virtual void at(double /*seconds*/) {} // a machine that runs along goes there
    virtual void follow(const Part&) {} // the same recording, only longer
    double rate = 0;                    // may change while it plays
    double due = 0;                     // seconds: when the next write happens. For chips on which every cycle counts.
    bool rough = false;                 // for a look at a place far ahead: what was before does not have to be exact
};
}
