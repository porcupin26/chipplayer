// What the panels show for an arcade machine: the voices of its FM chip, and the chip.
#include "ui/app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ui {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr uint32_t gold = 0xffc24a, pink = 0xff5fa8, mint = 0x7de8b0;

// Which operator bends which, for each of the eight algorithms
constexpr uint8_t bends[8][4] = { // bit n: is bent by operator n
    {0, 1, 2, 4}, {0, 0, 3, 4}, {0, 0, 2, 5}, {0, 1, 0, 6}, {0, 1, 0, 4}, {0, 1, 1, 1}, {0, 1, 0, 0}, {0, 0, 0, 0}};
struct Place { double x, y; };
constexpr Place places[8][4] = { // of the boxes, in a grid of 4 by 4; what is heard stands at the bottom
    {{1.5, 0}, {1.5, 1}, {1.5, 2}, {1.5, 3}}, {{.9, .5}, {2.1, .5}, {1.5, 1.6}, {1.5, 2.7}}, {{.9, 1.6}, {2.1, .5}, {2.1, 1.6}, {1.5, 2.7}}, {{.9, .5}, {.9, 1.6}, {2.1, 1.6}, {1.5, 2.7}},
    {{.9, 1.1}, {.9, 2.2}, {2.1, 1.1}, {2.1, 2.2}}, {{1.5, 1}, {.4, 2.3}, {1.5, 2.3}, {2.6, 2.3}}, {{.4, 1}, {.4, 2.3}, {1.5, 2.3}, {2.6, 2.3}}, {{0, 1.6}, {1, 1.6}, {2, 1.6}, {3, 1.6}}};

void meter(Canvas& c, Rect r, double level, Color groove, Color color) {
    c.round(r, r.h / 2, groove);
    if (level > .01) c.round({r.x, r.y, std::max(r.h, r.w * std::min(1., level)), r.h}, r.h / 2, color);
}
}

// The channels after the YM2151s' voices are whole chips that play samples.
int App::fmVoices() const { return shown ? shown->arcade.opms() * ar::opmVoices : 0; }
const ar::Part* App::samplesOf(int channel) const {
    const int n = channel - fmVoices() + (shown ? shown->arcade.opms() : 0);
    return arcade() && channel >= fmVoices() && n < int(shown->arcade.parts.size()) ? &shown->arcade.parts[size_t(n)] : nullptr;
}
int App::fmChip(int i) const { return std::clamp(i / ar::opmVoices, 0, ar::maxOpms - 1); }

void App::joystick(Canvas& c, double x, double y, double size) {
    c.round({x, y + size * .72, size, size * .28}, 3, 0x50505e);
    c.round({x + size * .3, y + size * .64, size * .4, size * .14}, 2, 0x2c2c36);
    c.line(x + size * .5, y + size * .7, x + size * .58, y + size * .28, 0xd8d8e0, size * .1);
    c.ball(x + size * .6, y + size * .2, size * .2, 0xff6a5c, 0xc01c1c);
    c.circle(x + size * .86, y + size * .83, size * .06, gold);
}

// The wave that the four operators make at this moment, computed as the chip does it
void App::drawFmWave(Canvas& c, Rect r, int i) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const double middle = r.y + r.h / 2;
    c.line(r.x + 3, middle, r.right() - 3, middle, Color(t.muted, .25f));
    const auto& f = view.fm[size_t(fmChip(i))];
    const int v = i % ar::opmVoices, algorithm = f.regs[size_t(0x20 + v)] & 7, feedback = f.regs[size_t(0x20 + v)] >> 3 & 7;
    if (!shown || levelOf(i) < .02) return;
    double loud[4], turn[4], least = 16;
    for (int op = 0; op < 4; ++op) {
        loud[op] = std::pow(10., -3 * (1 - double(f.level[size_t(v)][size_t(op)])));
        const int m = f.regs[size_t(ar::operatorRegister(0x40, op, v))] & 15;
        turn[op] = m ? m : .5;
        if (ar::isCarrier(algorithm, op)) least = std::min(least, turn[op]);
    }
    const int steps = int(std::clamp(r.w * unit * 1.5, 80., 900.));
    double before = 0, last = 0, peak = 1e-6;
    std::vector<double> wave;
    for (int k = -40; k <= steps; ++k) {
        const double at = 3. * k / steps / least; // three rounds of the lowest one that is heard
        double out[4], sum = 0;
        for (int op = 0; op < 4; ++op) {
            double by = 0;
            for (int m = 0; m < op; ++m) if (bends[algorithm][op] >> m & 1) by += 4 * out[m];
            if (!op && feedback) by = (before + last) * std::exp2(feedback - 7);
            out[op] = loud[op] * std::sin(2 * pi * (at * turn[op] + by));
            if (ar::isCarrier(algorithm, op)) sum += out[op];
        }
        before = std::exchange(last, out[0]);
        if (k < 0) continue;
        wave.push_back(sum);
        peak = std::max(peak, std::abs(sum));
    }
    std::vector<Point> points;
    const double height = levelOf(i) * (r.h / 2 - 5) / peak;
    for (size_t k = 0; k < wave.size(); ++k) points.push_back({r.x + 4 + (r.w - 8) * double(k) / double(wave.size() - 1), middle - wave[k] * height});
    c.polyline(points, color, 1.4);
}

void App::drawAlgorithm(Canvas& c, Rect r, int i) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const auto& f = view.fm[size_t(fmChip(i))];
    const int v = i % ar::opmVoices, algorithm = f.regs[size_t(0x20 + v)] & 7, feedback = f.regs[size_t(0x20 + v)] >> 3 & 7;
    const double step = std::min(r.w / 4, r.h / 4), box = step * .72, x0 = r.x + r.w / 2 - 2 * step + (step - box) / 2, y0 = r.y + (r.h - 4 * step) / 2 + (step - box) / 2;
    const auto at = [&](int op) { return Rect{x0 + places[algorithm][op].x * step, y0 + places[algorithm][op].y * step, box, box}; };
    const Color wire(t.muted, .8f);
    for (int op = 0; op < 4; ++op) {
        const Rect to = at(op);
        for (int m = 0; m < op; ++m) if (bends[algorithm][op] >> m & 1) { const Rect from = at(m); c.line(from.x + box / 2, from.bottom(), to.x + box / 2, to.y, wire, 1.3); }
        if (ar::isCarrier(algorithm, op)) c.line(to.x + box / 2, to.bottom(), to.x + box / 2, r.bottom() - 2, Color(color.rgb, .9f), 1.6);
    }
    if (feedback) {
        const Rect a = at(0);
        c.polyline({{a.x + box, a.y + box * .7}, {a.x + box * 1.35, a.y + box * .7}, {a.x + box * 1.35, a.y - box * .2}, {a.x + box / 2, a.y - box * .2}, {a.x + box / 2, a.y}}, wire, 1.2);
    }
    for (int op = 0; op < 4; ++op) {
        const Rect b = at(op);
        const float level = f.level[size_t(v)][size_t(op)];
        c.round(b, 2, t.panelTop);
        c.round(b, 2, Color(color.rgb, .15f + .85f * level));
        c.text(b, std::to_string(op + 1), box * .62, level > .5f ? Color(0x101014) : Color(t.cream), Font::Bold, Align::Center);
    }
}

void App::drawFmVoice(Canvas& c, Rect p, int i, bool live) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const bool silent = player.muted(i);
    const Rect scheme{p.x + 68, p.y + 20, 92, p.h - 28}, wave{p.x + 300, p.y + 20, p.w - 310, p.h - 48};
    const double ops = p.x + 170;
    if (!live) {
        c.text({p.x + 10, p.y + 5, 48, 14}, "VOICE", 10, t.muted, Font::Bold, Align::Center);
        c.text({p.x + 10, p.y + 18, 48, 36}, std::to_string(i + 1), 30, silent ? Color(t.dim) : color, Font::Bold, Align::Center);
        button(c, {p.x + 10, p.y + 58, 48, 20}, silent ? "OFF" : "ON", [this, i] { player.mute(i, !player.muted(i)); }, !silent, color);
        c.text({ops, p.y + 4, 120, 14}, "OPERATORS", 10.5, color, Font::Bold);
        c.text({wave.x + 2, p.y + 4, 80, 14}, "SHAPE", 10.5, color, Font::Bold);
        c.round(scheme, 3, t.pit);
        c.round(wave, 3, t.pit);
        for (int op = 0; op < 4; ++op) {
            c.text({ops + op * 31., p.y + 20, 24, 12}, std::to_string(op + 1), 10, t.muted, Font::Bold, Align::Center);
            c.round({ops + op * 31. + 8, p.y + 34, 8, p.h - 58}, 3, t.groove);
        }
        return;
    }
    const auto& f = view.fm[size_t(fmChip(i))];
    const int v = i % ar::opmVoices, how = f.regs[size_t(0x20 + v)];
    meter(c, {p.x + 12, p.y + 88, 34, 6}, levelOf(i), t.groove, color);
    c.circle(p.x + 54, p.y + 91, 3, f.key[size_t(v)] ? Color(0xff5040) : Color(0x4a2a30));
    c.text({p.x + 70, p.y + 4, 96, 14}, "ALGORITHM " + std::to_string((how & 7) + 1), 10.5, color, Font::Bold);
    drawAlgorithm(c, scheme, i);
    for (int op = 0; op < 4; ++op) {
        const Rect track{ops + op * 31. + 8, p.y + 34, 8, p.h - 58};
        const double level = f.level[size_t(v)][size_t(op)], h = std::max(0., track.h * level);
        if (h > 2) c.round({track.x + 1, track.bottom() - h, 6, h}, 2.5, ar::isCarrier(how & 7, op) ? color : Color(t.muted));
        const double y = track.y + track.h * std::min(1., (f.regs[size_t(ar::operatorRegister(0x60, op, v))] & 127) / 80.); // its volume
        c.line(track.x - 3, y, track.right() + 3, y, t.cream, 1.5);
        const int m = f.regs[size_t(ar::operatorRegister(0x40, op, v))] & 15;
        c.text({track.x - 10, p.bottom() - 20, 28, 13}, m ? "x" + std::to_string(m) : "x\xc2\xbd", 10.5, t.cream, Font::Regular, Align::Center);
    }
    drawFmWave(c, wave, i);
    c.text({wave.x, p.bottom() - 24, 60, 18}, noteOf(i), 14, t.cream, Font::Bold);
    lamp(c, {p.right() - 96, p.bottom() - 24, 26, 17}, "L", how & 0x40, color);
    lamp(c, {p.right() - 66, p.bottom() - 24, 26, 17}, "R", how & 0x80, color);
    lamp(c, {p.right() - 36, p.bottom() - 24, 26, 17}, "N", v == 7 && f.regs[0x0f] & 0x80, color); // noise
}

void App::drawFmChip(Canvas& c, bool live) {
    const auto& t = theme();
    const Rect a = chipArea;
    const bool wide = shape == Shape::Wide;
    const auto& g = view.fm[0].regs;
    const Rect levels = wide ? Rect{a.x + 640, a.y + 54, a.w - 650, 8} : Rect{a.right() - 130, a.y + 54, 120, 6};
    if (!live) {
        panel(c, a, "SOUND CHIP", gold);
        if (!wide) return;
        const Rect chip{a.x + 14, a.y + 26, 130, 46};
        const int others = channels() - fmVoices();
        for (int i = 0; i < 12; ++i) {
            const double x = chip.x + 6 + (chip.w - 16) * i / 11;
            c.gradient({x, chip.y, 4, 6}, 0xd8d8d0, 0x84847c);
            c.gradient({x, chip.bottom() - 6, 4, 6}, 0x84847c, 0xd8d8d0);
        }
        c.gradient({chip.x, chip.y + 5, chip.w, chip.h - 10}, 0x3c3c40, 0x1c1c20, 2);
        c.text({chip.x + 10, chip.y + 7, 110, 15}, fmVoices() ? "YAMAHA" : "SAMPLES", 9.5, 0x909098, Font::Bold);
        c.text({chip.x + 10, chip.y + 20, 110, 15}, fmVoices() ? "YM2151" : ar::nameOf(shown->arcade.parts[0].kind), 13, 0xe0e0e4, Font::Mono);
        if (fmVoices() == ar::opmVoices) for (int i = 0; i < std::min(others, 4); ++i) { // beside the eight voices there is no other room for them
            const int channel = fmVoices() + i;
            const Rect b{levels.x + i % 2 * (levels.w / 2 + 3), a.y + 8 + i / 2 * 21., levels.w / 2 - 3, 18};
            button(c, b, "", [this, channel] { player.mute(channel, !player.muted(channel)); }, false);
            c.text({b.x + 7, b.y, b.w - 14, b.h}, samplesOf(channel) ? ar::nameOf(samplesOf(channel)->kind) : "", 11, player.muted(channel) ? Color(t.dim) : Color(t.voice[i % 4]), Font::Bold);
        }
        if (shown) {
            char text[64];
            std::snprintf(text, sizeof text, "%s%.2f MHz", shown->arcade.opms() > 1 ? "two, " : "", shown->arcade.parts[0].clock / 1e6);
            c.text({a.x + 158, a.y + 26, 150, 16}, text, 12, t.cream);
            c.text({a.x + 158, a.y + 46, 190, 16}, shown->arcade.system, 12, t.muted);
        }
        if (!others || fmVoices() != ar::opmVoices) c.text({levels.x, a.y + 34, 80, 14}, "LEVEL", 10.5, t.muted, Font::Bold);
        return;
    }
    if (wide && fmVoices() == ar::opmVoices) for (int i = 0; i < std::min(channels() - fmVoices(), 4); ++i) {
        const Rect b{levels.x + i % 2 * (levels.w / 2 + 3), a.y + 8 + i / 2 * 21., levels.w / 2 - 3, 18};
        meter(c, {b.x + b.w * .5, b.y + 7, b.w * .5 - 8, 5}, view.chips[size_t(i)], t.groove, t.voice[i % 4]);
    }
    const double x = wide ? a.x + 390 : a.x + 40, y = wide ? a.y + 48 : a.y + 50, radius = wide ? 15 : 10, step = wide ? 62 : 56;
    knob(c, x, y, radius, g[0x18] / 255., 0, gold, "LFO", std::to_string(g[0x18]));
    knob(c, x + step, y, radius, (view.fmVibrato & 127) / 127., 0, gold, "PITCH", std::to_string(view.fmVibrato & 127));
    knob(c, x + 2 * step, y, radius, view.fmTremolo / 127., 0, gold, "LEVEL", std::to_string(view.fmTremolo));
    lamp(c, wide ? Rect{a.x + 566, a.y + 36, 56, 22} : Rect{a.right() - 130, a.y + 24, 60, 20}, "NOISE", g[0x0f] & 0x80, pink);
    for (int i = 0; i < 2; ++i) meter(c, {levels.x, levels.y + i * (levels.h + 5), levels.w, levels.h}, (20 * std::log10(std::max(1e-4, double(view.peak[i]))) + 48) / 48, t.groove, mint);
}
}
