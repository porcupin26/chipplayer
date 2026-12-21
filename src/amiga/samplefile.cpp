#include "module.h"
#include "library.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace pr {
namespace {
uint32_t big32(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint32_t big16(const uint8_t* p) { return uint32_t(p[0] << 8 | p[1]); }
uint32_t little32(const uint8_t* p) { return uint32_t(p[3]) << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
uint32_t little16(const uint8_t* p) { return uint32_t(p[1] << 8 | p[0]); }

struct Chunk { const uint8_t* data = nullptr; size_t size = 0; };
// The parts of an IFF or RIFF file. A part that ends behind the file is cut there.
Chunk find(const std::vector<uint8_t>& f, const char* id, bool big) {
    for (size_t at = 12; at + 8 <= f.size();) {
        const size_t size = big ? big32(&f[at + 4]) : little32(&f[at + 4]), room = f.size() - at - 8;
        if (!std::memcmp(&f[at], id, 4)) return {f.data() + at + 8, std::min(size, room)};
        if (size >= room) break;
        at += 8 + size + (size & 1);
    }
    return {};
}
int8_t eight(double x) { return int8_t(std::clamp(int(std::lround(x * 128)), -128, 127)); }

// PCM of any common kind, made mono
bool convert(Sample& s, Chunk data, int bits, int channels, bool isFloat, bool big) {
    const size_t width = size_t(bits + 7) / 8, frame = width * size_t(channels);
    if (channels < 1 || channels > 32 || width < 1 || width > 8 || data.size < frame || (isFloat && width != 4 && width != 8)) return false;
    for (size_t at = 0; at + frame <= data.size && s.data.size() < (16u << 20); at += frame) {
        double sum = 0;
        for (int c = 0; c < channels; ++c) {
            const uint8_t* p = data.data + at + size_t(c) * width;
            uint64_t v = 0;
            for (size_t k = 0; k < width; ++k) v = v << 8 | p[big ? k : width - 1 - k];
            double x = 0;
            if (isFloat && width == 4) { const auto u = uint32_t(v); float y; std::memcpy(&y, &u, 4); x = y; }
            else if (isFloat) std::memcpy(&x, &v, 8);
            else if (width == 1 && !big) x = (double(v) - 128) / 128;                      // WAV counts 8 bits from 0
            else x = double(int64_t(v << (64 - 8 * width))) / 9223372036854775808.;
            sum += std::isfinite(x) ? x : 0;
        }
        s.data.push_back(eight(sum / channels));
    }
    return !s.data.empty();
}
void setLoop(Sample& s, size_t from, size_t length) {
    if (from >= s.data.size() || length < 2) return;
    s.loopStart = uint32_t(from);
    s.loopLength = uint32_t(std::min(length, s.data.size() - from));
    s.data.resize(size_t(s.loopStart) + s.loopLength); // Paula repeats what it has just played
}
}

bool readSample(const ModuleFile& file, Sample& out) {
    const auto& f = file.data;
    if (f.size() < 24) return false;
    Sample s;
    s.name = toUtf8(pathFromUtf8(file.name).stem());
    if (!std::memcmp(f.data(), "RIFF", 4) && !std::memcmp(&f[8], "WAVE", 4)) {
        const auto format = find(f, "fmt ", false), data = find(f, "data", false), loops = find(f, "smpl", false);
        if (format.size < 16 || !data.size) return false;
        uint32_t kind = little16(format.data);
        if (kind == 0xfffe && format.size >= 26) kind = little16(format.data + 24);
        if (kind != 1 && kind != 3) return false;
        s.rate = little32(format.data + 4);
        if (!convert(s, data, int(little16(format.data + 14)), int(little16(format.data + 2)), kind == 3, false)) return false;
        if (loops.size >= 60 && little32(loops.data + 28)) setLoop(s, little32(loops.data + 44), size_t(little32(loops.data + 48)) - little32(loops.data + 44) + 1);
    } else if (!std::memcmp(f.data(), "FORM", 4) && !std::memcmp(&f[8], "8SVX", 4)) {
        const auto head = find(f, "VHDR", true), body = find(f, "BODY", true);
        if (head.size < 20 || !body.size) return false;
        const size_t once = big32(head.data), repeat = big32(head.data + 4);
        const int octaves = std::max<int>(1, head.data[14]), packing = head.data[15];
        s.rate = big16(head.data + 12);
        if (packing == 1 && body.size > 2) { // Fibonacci steps, two in each byte
            static constexpr int steps[] = {-34, -21, -13, -8, -5, -3, -2, -1, 0, 1, 2, 3, 5, 8, 13, 21};
            int x = int8_t(body.data[1]);
            for (size_t i = 2; i < body.size; ++i) for (int n : {body.data[i] >> 4, body.data[i] & 15}) s.data.push_back(int8_t(x = int8_t(x + steps[n])));
        } else if (packing == 0) {
            s.data.assign(reinterpret_cast<const int8_t*>(body.data), reinterpret_cast<const int8_t*>(body.data) + body.size);
        } else return false;
        if (once + repeat > 0 && once + repeat < s.data.size() && octaves > 1) s.data.resize(once + repeat); // the highest octave comes first
        if (repeat > 1) setLoop(s, once, repeat);
    } else if (!std::memcmp(f.data(), "FORM", 4) && (!std::memcmp(&f[8], "AIFF", 4) || !std::memcmp(&f[8], "AIFC", 4))) {
        const auto common = find(f, "COMM", true), data = find(f, "SSND", true);
        if (common.size < 18 || data.size < 9) return false;
        if (f[11] == 'C' && (common.size < 22 || std::memcmp(common.data + 18, "NONE", 4))) return false;
        const int exponent = int(big16(common.data + 8) & 0x7fff) - 16383;
        s.rate = std::ldexp(double(big32(common.data + 10)), exponent - 31);
        if (!convert(s, {data.data + 8, data.size - 8}, int(big16(common.data + 6)), int(big16(common.data)), false, true)) return false;
    } else return false;
    if (!(s.rate >= 100 && s.rate <= 400000) || s.data.empty()) s.rate = Sample::periodRate;
    if (s.data.empty()) return false;
    out = std::move(s);
    return true;
}
}
