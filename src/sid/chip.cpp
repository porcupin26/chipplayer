#include "chip.h"
#include "SID.h"
#include "WaveformCalculator.h"
#include <algorithm>
#include <cmath>

namespace sr {
using reSIDfp::SID;

namespace {
reSIDfp::CombinedWaveforms strength(int i) { return i == 0 ? reSIDfp::WEAK : i == 2 ? reSIDfp::STRONG : reSIDfp::AVERAGE; }
reSIDfp::CapsType capacitors(int i) { return i == 0 ? reSIDfp::CAPS2200 : i == 2 ? reSIDfp::CAPS330 : reSIDfp::CAPS470; }
}

bool ChipConfig::operator==(const ChipConfig& o) const {
    return is8580 == o.is8580 && ntsc == o.ntsc && digiBoost == o.digiBoost && strongPS == o.strongPS && filterOn == o.filterOn &&
           curve6581 == o.curve6581 && range6581 == o.range6581 && curve8580 == o.curve8580 && leakage == o.leakage &&
           digi6581 == o.digi6581 && dcBlock == o.dcBlock && caps == o.caps && combined == o.combined && noise == o.noise;
}

Chip::Chip() : sid(new SID) {}
Chip::~Chip() = default;

void Chip::prepare(double sampleRate, const ChipConfig& config) {
    rate = sampleRate;
    sid->setSamplingParameters(config.clock(), reSIDfp::RESAMPLE, rate);
    current = ChipConfig{};
    current.ntsc = config.ntsc;
    sid->setFilter6581Curve(.5); sid->setFilter6581Range(.5); sid->setFilter8580Curve(.5);
    sid->set6581caps(capacitors(current.caps)); sid->setCombinedWaveforms(strength(current.combined));
    sid->setDacLeakage(current.leakage); sid->setOffset6581(current.digi6581); sid->setDCBRes(current.dcBlock);
    sid->setNoiseLevel(current.noise); sid->enableStrongPS(current.strongPS); sid->enableFilter(current.filterOn);
    sid->setChipModel(reSIDfp::MOS6581);
    configure(config);
    reset();
}

void Chip::configure(const ChipConfig& c) {
    if (c.ntsc != current.ntsc) sid->setSamplingParameters(c.clock(), reSIDfp::RESAMPLE, rate);
    if (c.combined != current.combined) sid->setCombinedWaveforms(strength(c.combined));
    if (c.is8580 != current.is8580) sid->setChipModel(c.is8580 ? reSIDfp::CSG8580 : reSIDfp::MOS6581);
    if (c.leakage != current.leakage) sid->setDacLeakage(c.leakage);
    if (c.digi6581 != current.digi6581) sid->setOffset6581(c.digi6581);
    if (c.curve6581 != current.curve6581) sid->setFilter6581Curve(c.curve6581);
    if (c.range6581 != current.range6581) sid->setFilter6581Range(c.range6581);
    if (c.curve8580 != current.curve8580) sid->setFilter8580Curve(c.curve8580);
    if (c.caps != current.caps) sid->set6581caps(capacitors(c.caps));
    if (c.dcBlock != current.dcBlock) sid->setDCBRes(c.dcBlock);
    if (c.noise != current.noise) sid->setNoiseLevel(c.noise);
    if (c.strongPS != current.strongPS) sid->enableStrongPS(c.strongPS);
    if (c.filterOn != current.filterOn) {
        sid->enableFilter(c.filterOn);
        sid->write(0x17, shadow[0x17]);
    }
    current = c;
    applyInput(0);
}

void Chip::reset() {
    sid->reset();
    sid->enableStrongPS(current.strongPS); // the reset clears it
    shadow.fill(0);
    applyInput(0);
}
void Chip::settle(double seconds) {
    int16_t scratch[256];
    for (int left = int(seconds * rate); left > 0; left -= 256) sid->clock(scratch, std::min(left, 256));
}
void Chip::follow(const Chip& other) {
    configure(other.current);
    for (int r = 0; r < registerCount; ++r) write(r, other.reg(r));
    sid->copyState(*other.sid);
}
void Chip::alignOscillator(int voice, const Chip& other) { sid->alignOscillator(voice, *other.sid); }
void Chip::write(int r, uint8_t value) {
    shadow[size_t(r)] = value;
    sid->write(r, value);
}
uint8_t Chip::envelope(int voice) const { return sid->envelope(voice); }
uint8_t Chip::oscillator3() const { return sid->peek(0x1b); }
void Chip::applyInput(float sample) {
    // Digi boost is a resistor from EXT IN to ground, which the emulation models as a constant input.
    const double boost = current.is8580 && current.digiBoost ? -32768 : 0;
    sid->input(int(std::clamp(std::lround(boost + sample * 32767.), -32768l, 32767l)));
}
void Chip::extIn(float sample) { applyInput(std::clamp(sample, -1.f, 1.f)); }
void Chip::render(int16_t* out, int samples) { if (samples > 0) sid->clock(out, samples); }
int Chip::clock(unsigned cycles, int16_t* out) { return sid->clock(cycles, out); }

Readback::Readback() : sid(new SID) {}
Readback::~Readback() = default;
void Readback::reset(uint8_t volume) { sid->reset(); sid->write(0x18, volume); }
void Readback::write(int reg, uint8_t value) { sid->write(reg, value); }
uint8_t Readback::read(int reg) { return sid->read(reg); }
void Readback::run(unsigned cycles) { sid->clockSilent(cycles); }

void warmChipTables() {
    auto* waves = reSIDfp::WaveformCalculator::getInstance();
    for (auto model : {reSIDfp::MOS6581, reSIDfp::CSG8580})
        for (int i = 0; i < 3; ++i) waves->buildPulldownTable(model, strength(i));
}
}
