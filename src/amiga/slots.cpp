#include "module.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace pr {
namespace {
constexpr size_t longestWave = 512; // a loop up to this length is taken for a waveform with a pitch of its own

bool silent(const std::vector<int8_t>& d) { return std::all_of(d.begin(), d.end(), [&](int8_t v) { return v == d.front(); }); }

// The shortest part that a waveform repeats
size_t unitOf(const std::vector<int8_t>& d) {
    for (size_t n = 2; n <= d.size() / 2; ++n)
        if (d.size() % n == 0 && std::equal(d.begin() + std::ptrdiff_t(n), d.end(), d.begin())) return n;
    return d.size();
}
}

Slots findSlots(const Recording& r, const std::vector<uint32_t>& address) {
    Slots out;
    out.ofEvent.assign(r.events.size(), -1);
    const auto names = [](Event e) { return e <= Event::Swap; };
    if (address.empty()) { // a tracker's samples have their loops already
        out.slots = r.samples;
        for (size_t i = 0; i < r.events.size(); ++i) if (names(r.events[i].type)) out.ofEvent[i] = int(r.events[i].value);
        return out;
    }

    // What follows each start, if it comes before the sample has run through
    struct Open { int start = -1, next = -1; double left = 0, period = 428; uint32_t since = 0; };
    std::vector<Open> open(size_t(r.channels));
    std::vector<int> loopOf(r.events.size(), -2);       // per start: the event that set its loop, -1 for none, -2 when it was cut off
    std::map<int, std::map<int, int>> seen;             // per sample: how often each loop followed it; -1 is the whole sample again
    const auto move = [&](Open& o, uint32_t to) {
        const bool running = o.left > 0;
        o.left -= (to - o.since) / o.period;
        o.since = to;
        if (o.start < 0 || !running || o.left > 0) return;
        loopOf[size_t(o.start)] = o.next;
        ++seen[int(r.events[size_t(o.start)].value)][o.next < 0 ? -1 : int(r.events[size_t(o.next)].value)];
    };
    for (size_t i = 0; i < r.events.size(); ++i) {
        const auto& e = r.events[i];
        auto& o = open[e.channel];
        move(o, e.cycle);
        switch (e.type) {
        case Event::Period: o.period = std::max(shortestPeriod, e.value / 256.); break;
        case Event::Start: o.start = int(i); o.next = -1; o.left = double(r.samples[e.value].data.size()) - e.extra; break;
        case Event::Next: if (o.start >= 0 && o.left > 0 && o.next < 0) o.next = int(i); break;
        case Event::Stop: o.start = -1; o.left = 0; break;
        default: break;
        }
    }
    for (auto& o : open) move(o, r.cycles);

    std::map<std::pair<int, int>, int> known; // sample and loop
    const auto slot = [&](int sample, int loop) {
        const auto [it, fresh] = known.insert({{sample, loop}, int(out.slots.size())});
        if (!fresh) return it->second;
        const auto& first = r.samples[size_t(sample)].data;
        Sample s;
        s.data = first;
        if (loop == -1) s.loopLength = uint32_t(first.size());
        else if (loop >= 0) {
            const auto& second = r.samples[size_t(loop)].data;
            const uint32_t from = address[size_t(loop)] - address[size_t(sample)];
            if (second.size() <= 4 && silent(second)) s.loopLength = 0; // a moment of nothing, over and over
            else if (address[size_t(loop)] >= address[size_t(sample)] && from + second.size() <= first.size() &&
                     std::equal(second.begin(), second.end(), first.begin() + std::ptrdiff_t(from))) {
                s.loopStart = from;
                s.loopLength = uint32_t(second.size());
            } else {
                s.loopStart = uint32_t(first.size());
                s.loopLength = uint32_t(second.size());
                s.data.insert(s.data.end(), second.begin(), second.end());
            }
        }
        if (s.loopLength == s.data.size() && silent(s.data)) s.loopLength = 0;
        // A short loop has a pitch, so a key can play it at its own. For other samples nobody knows; they get ProTracker's C-2.
        if (!s.loopStart && s.loopLength == s.data.size() && s.data.size() <= longestWave) {
            const size_t unit = unitOf(s.data);
            s.data.resize(unit);
            s.loopLength = uint32_t(unit);
            s.rate = 440 * std::exp2(-9 / 12.) * double(unit);
        }
        // Several recorded ones can come to the same
        for (size_t i = 0; i < out.slots.size(); ++i) if (out.slots[i] == s) return it->second = int(i);
        out.slots.push_back(std::move(s));
        return it->second;
    };
    for (size_t i = 0; i < r.events.size(); ++i) {
        const auto& e = r.events[i];
        if (e.type == Event::Start) {
            const int sample = int(e.value);
            int loop = loopOf[i];
            if (loop >= 0) loop = int(r.events[size_t(loop)].value);
            if (loop == -2) { // cut off: as it went at other times
                const auto it = seen.find(sample);
                if (it != seen.end()) loop = std::max_element(it->second.begin(), it->second.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
                else loop = r.samples[size_t(sample)].data.size() <= longestWave ? -1 : -2;
            }
            out.ofEvent[i] = slot(sample, loop);
        } else if (e.type == Event::Next || e.type == Event::Swap) {
            out.ofEvent[i] = slot(int(e.value), -1);
        }
    }
    for (int loop : loopOf) if (loop >= 0) out.ofEvent[size_t(loop)] = -1;
    return out;
}
}
