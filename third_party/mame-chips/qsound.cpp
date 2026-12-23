// license:BSD-3-Clause
// copyright-holders:superctr, Valley Bell
// See qsound.h for what is different from MAME's qsoundhle.cpp.
#include "qsound.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

void QSound::reset() {
    voices.fill({});
    adpcm.fill({});
    place.fill(0x120);
    out.fill(0);
    line.fill(0);
    at = turn = 0;
    length = 6;
    feedback = last = 0;
}

void QSound::write(uint8_t reg, uint16_t value) {
    if (reg < 0x80) {
        auto& v = voices[reg >> 3];
        switch (reg & 7) {
        case 0: voices[((reg >> 3) + 1) % 16].bank = value; break; // applies to the next one
        case 1: v.addr = int16_t(value); break;
        case 2: v.rate = value; break;
        case 3: v.phase = value; break;
        case 4: v.loop = int16_t(value); break;
        case 5: v.end = int16_t(value); break;
        case 6: v.volume = int16_t(value); break;
        default: break;
        }
    } else if (reg < 0x93) place[reg - 0x80u] = value;
    else if (reg == 0x93) feedback = int16_t(value);
    else if (reg >= 0xba && reg < 0xca) voices[reg - 0xbau].echo = int16_t(value);
    else if (reg >= 0xca && reg < 0xd6) {
        auto& a = adpcm[(reg - 0xcau) / 4];
        switch ((reg - 0xca) % 4) {
        case 0: a.start = value; break;
        case 1: a.end = value; break;
        case 2: a.bank = value; break;
        default: a.volume = int16_t(value); break;
        }
    } else if (reg >= 0xd6 && reg < 0xd9) adpcm[reg - 0xd6u].flag = value;
    else if (reg == 0xd9) length = std::clamp(int(value) - 0x554, 0, 1024);
}

void QSound::sample(int32_t& left, int32_t& right) {
    int32_t echo = 0;
    for (size_t i = 0; i < 16; ++i) {
        auto& v = voices[i];
        const auto s = int16_t(v.volume * (read(v.bank, uint16_t(v.addr)) * 256) >> 14);
        out[i] = silent >> i & 1 ? int16_t(0) : s;
        echo += int32_t(uint32_t(out[i] * v.echo) << 2);
        int64_t next = int64_t(v.rate) + (int64_t(v.addr) * 4096 | v.phase >> 4);
        if (next >> 12 >= v.end) next -= int64_t(v.loop) * 4096;
        next = std::clamp<int64_t>(next, -0x8000000, 0x7ffffff);
        v.addr = int16_t(next >> 12);
        v.phase = uint16_t(next << 4);
    }
    // One of the three every third sample, a nibble at a time
    const size_t which = size_t(turn % 3);
    auto& a = adpcm[which];
    int16_t before = out[16 + which];
    int step;
    if (turn < 3) {
        if (a.addr == a.end) a.now = 0;
        if (a.flag) { before = 0; a.flag = 0; a.step = 10; a.now = a.volume; a.addr = a.start; }
        step = read(a.bank, a.addr) >> 4;
    } else step = int8_t(read(a.bank, a.addr++) << 4) >> 4;
    int32_t delta = (1 + std::abs(step * 2)) * a.step >> 1;
    if (step <= 0) delta = -delta;
    delta = std::clamp<int32_t>(delta + before, -32768, 32767);
    static constexpr int growth[8] = {58, 58, 58, 58, 77, 102, 128, 154}; // as in Yamaha's ADPCM, of 64
    a.step = int16_t(std::clamp(a.step * growth[std::min(7, std::abs(step))] >> 6, 1, 2000));
    out[16 + which] = silent >> (16 + which) & 1 ? int16_t(0) : int16_t(delta * a.now >> 16);
    if (++turn > 5) turn = 0;

    int32_t old = line[size_t(at)];
    const int32_t was = last;
    last = int16_t(old);
    old = (old + was) >> 1;
    line[size_t(at)] = int16_t((int64_t(echo) + int64_t(old) * feedback * 4) >> 16);
    if (++at >= std::max(1, length)) at = 0;

    double sum[2] = {double(old), double(old)};
    for (size_t i = 0; i < 19; ++i) {
        const int p = std::clamp(int(place[i]) - 0x110, 0, 32); // left to right
        sum[0] += out[i] * std::sqrt((32 - p) / 32.);
        sum[1] += out[i] * std::sqrt(p / 32.);
    }
    left = int32_t(std::clamp(sum[0], -32767., 32767.));
    right = int32_t(std::clamp(sum[1], -32767., 32767.));
}
