// What the panels show for an arcade machine: the voices of its FM chip, and the chip.
#include "ui/app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace ui {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr uint32_t gold = 0xffc24a, mint = 0x7de8b0;

struct Place { double x, y; };
constexpr Place places[8][4] = { // of the boxes, in a grid of 4 by 4; what is heard stands at the bottom
    {{1.5, 0}, {1.5, 1}, {1.5, 2}, {1.5, 3}}, {{.9, .5}, {2.1, .5}, {1.5, 1.6}, {1.5, 2.7}}, {{.9, 1.6}, {2.1, .5}, {2.1, 1.6}, {1.5, 2.7}}, {{.9, .5}, {.9, 1.6}, {2.1, 1.6}, {1.5, 2.7}},
    {{.9, 1.1}, {.9, 2.2}, {2.1, 1.1}, {2.1, 2.2}}, {{1.5, 1}, {.4, 2.3}, {1.5, 2.3}, {2.6, 2.3}}, {{.4, 1}, {.4, 2.3}, {1.5, 2.3}, {2.6, 2.3}}, {{0, 1.6}, {1, 1.6}, {2, 1.6}, {3, 1.6}}};

void meter(Canvas& c, Rect r, double level, Color groove, Color color) {
    c.round(r, r.h / 2, groove);
    if (level > .01) c.round({r.x, r.y, std::max(r.h, r.w * std::min(1., level)), r.h}, r.h / 2, color);
}
}

const ar::Voice& App::arcadeVoice(int i) const { return view.voices[size_t(std::clamp(i, 0, int(view.voices.size()) - 1))]; }
std::string App::arcadeName(int i) const {
    const auto& v = arcadeVoice(i);
    const std::string name = v.name;
    int same = 0; // of that name; a single one needs no number
    for (int k = 0; k < channels() && k < int(view.voices.size()); ++k) same += name == view.voices[size_t(k)].name;
    return same > 1 ? name + " " + std::to_string(v.number) : name;
}

void App::joystick(Canvas& c, double x, double y, double size) {
    c.round({x, y + size * .72, size, size * .28}, 3, 0x50505e);
    c.round({x + size * .3, y + size * .64, size * .4, size * .14}, 2, 0x2c2c36);
    c.line(x + size * .5, y + size * .7, x + size * .58, y + size * .28, 0xd8d8e0, size * .1);
    c.ball(x + size * .6, y + size * .2, size * .2, 0xff6a5c, 0xc01c1c);
    c.circle(x + size * .86, y + size * .83, size * .06, gold);
}

// The wave of a voice at this moment, computed as the chip does it
void App::drawArcadeWave(Canvas& c, Rect r, int i) {
    const auto& t = theme();
    const Color color = player.muted(i) ? Color(t.dim) : Color(t.voice[i % t.voices]);
    const double middle = r.y + r.h / 2;
    c.line(r.x + 3, middle, r.right() - 3, middle, Color(t.muted, .25f));
    const auto& v = arcadeVoice(i);
    const double level = levelOf(i);
    if (!shown || level < .02) return;
    const int steps = int(std::clamp(r.w * unit * 1.5, 80., 900.));
    std::vector<double> wave;
    double peak = 1;
    if (v.shape == ar::Voice::Fm) {
        double loud[4]{}, least = 16, before = 0, last = 0;
        for (int op = 0; op < v.operators; ++op) {
            loud[op] = std::pow(10., -3 * (1 - double(v.op[size_t(op)].level)));
            if (ar::isCarrier(v, op)) least = std::min(least, double(v.op[size_t(op)].multiple));
        }
        peak = 1e-6;
        for (int k = -40; k <= steps; ++k) {
            const double at = 3. * k / steps / least; // three rounds of the lowest one that is heard
            double out[4]{}, sum = 0;
            for (int op = 0; op < v.operators; ++op) {
                double by = 0;
                for (int m = 0; m < op; ++m) if (ar::bentBy(v, op) >> m & 1) by += 4 * out[m];
                if (!op && v.feedback) by = (before + last) * std::exp2(v.feedback - 7);
                out[op] = loud[op] * std::sin(2 * pi * (at * v.op[size_t(op)].multiple + by));
                if (ar::isCarrier(v, op)) sum += out[op];
            }
            before = std::exchange(last, out[0]);
            if (k < 0) continue;
            wave.push_back(sum);
            peak = std::max(peak, std::abs(sum));
        }
    } else {
        const double turns = std::clamp(440 * std::exp2((v.pitch - 69) / 12.) * .012, 1., 24.);
        const auto seed = uint32_t(time * 50) * 7919u;
        for (int k = 0; k <= steps; ++k) {
            const double x = turns * k / steps, phase = x - std::floor(x);
            double y = 0;
            switch (v.shape) {
            case ar::Voice::Pulse: y = phase < v.duty ? 1 : -1; break;
            case ar::Voice::Triangle: y = phase < .5 ? 4 * phase - 1 : 3 - 4 * phase; break;
            case ar::Voice::Wave: y = v.wave[size_t(phase * 32) & 31] / 15.5 - 1; break;
            default: { uint32_t n = uint32_t(k / 2) + seed; n = (n ^ n >> 13) * 1540483477u; y = (n >> 8 & 255) / 127.5 - 1; if (v.shape == ar::Voice::Sample) y *= std::sin(pi * k / steps) * .8; }
            }
            wave.push_back(y);
        }
    }
    std::vector<Point> points;
    const double height = level * (r.h / 2 - 5) / peak;
    for (size_t k = 0; k < wave.size(); ++k) points.push_back({r.x + 4 + (r.w - 8) * double(k) / double(wave.size() - 1), middle - wave[k] * height});
    c.polyline(points, color, 1.4);
}

void App::drawAlgorithm(Canvas& c, Rect r, int i) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const auto& v = arcadeVoice(i);
    static constexpr Place two[2][2] = {{{1.5, .8}, {1.5, 2.2}}, {{.9, 1.5}, {2.1, 1.5}}};
    const double step = std::min(r.w / 4, r.h / 4), box = step * .72, x0 = r.x + r.w / 2 - 2 * step + (step - box) / 2, y0 = r.y + (r.h - 4 * step) / 2 + (step - box) / 2;
    const auto at = [&](int op) { const auto p = v.operators == 2 ? two[v.algorithm & 1][op] : places[v.algorithm & 7][op]; return Rect{x0 + p.x * step, y0 + p.y * step, box, box}; };
    const Color wire(t.muted, .8f);
    for (int op = 0; op < v.operators; ++op) {
        const Rect to = at(op);
        for (int m = 0; m < op; ++m) if (ar::bentBy(v, op) >> m & 1) { const Rect from = at(m); c.line(from.x + box / 2, from.bottom(), to.x + box / 2, to.y, wire, 1.3); }
        if (ar::isCarrier(v, op)) c.line(to.x + box / 2, to.bottom(), to.x + box / 2, r.bottom() - 2, Color(color.rgb, .9f), 1.6);
    }
    if (v.feedback) {
        const Rect a = at(0);
        c.polyline({{a.x + box, a.y + box * .7}, {a.x + box * 1.35, a.y + box * .7}, {a.x + box * 1.35, a.y - box * .2}, {a.x + box / 2, a.y - box * .2}, {a.x + box / 2, a.y}}, wire, 1.2);
    }
    for (int op = 0; op < v.operators; ++op) {
        const Rect b = at(op);
        const float level = v.op[size_t(op)].level;
        c.round(b, 2, t.panelTop);
        c.round(b, 2, Color(color.rgb, .15f + .85f * level));
        c.text(b, std::to_string(op + 1), box * .62, level > .5f ? Color(0x101014) : Color(t.cream), Font::Bold, Align::Center);
    }
}

void App::drawArcadeVoice(Canvas& c, Rect p, int i, bool live) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const bool silent = player.muted(i);
    const auto& v = arcadeVoice(i);
    const bool fm = v.shape == ar::Voice::Fm;
    const Rect scheme{p.x + 68, p.y + 20, 92, p.h - 28};
    const double ops = p.x + 170, x = fm ? p.x + (v.operators == 2 ? 238 : 300) : p.x + 68;
    const Rect wave{x, p.y + 20, p.right() - 10 - x, p.h - 48};
    if (!live) {
        c.text({p.x + 10, p.y + 5, 48, 14}, "VOICE", 10, t.muted, Font::Bold, Align::Center);
        c.text({p.x + 6, p.y + 18, 56, p.h * .34}, std::to_string(i + 1), std::min(30., p.h * .29), silent ? Color(t.dim) : color, Font::Bold, Align::Center);
        button(c, {p.x + 10, p.y + p.h * .55, 48, 20}, silent ? "OFF" : "ON", [this, i] { player.mute(i, !player.muted(i)); }, !silent, color);
        return;
    }
    meter(c, {p.x + 12, p.bottom() - 16, 34, 6}, levelOf(i), t.groove, color);
    c.circle(p.x + 54, p.bottom() - 13, 3, v.on ? Color(0xff5040) : Color(0x4a2a30));
    c.text({p.x + 70, p.y + 4, 100, 14}, fm ? "ALGORITHM " + std::to_string(v.algorithm + 1) : arcadeName(i), 10.5, color, Font::Bold);
    if (fm) {
        c.text({ops, p.y + 4, 120, 14}, "OPERATORS", 10.5, color, Font::Bold);
        c.text({wave.x + 2, p.y + 4, 90, 14}, arcadeName(i), 10.5, color, Font::Bold);
        c.round(scheme, 3, t.pit);
        drawAlgorithm(c, scheme, i);
        for (int op = 0; op < v.operators; ++op) {
            const auto& o = v.op[size_t(op)];
            const Rect track{ops + op * 31. + 8, p.y + 34, 8, p.h - 58};
            c.text({track.x - 8, p.y + 20, 24, 12}, std::to_string(op + 1), 10, t.muted, Font::Bold, Align::Center);
            c.round(track, 3, t.groove);
            const double h = std::max(0., track.h * double(o.level));
            if (h > 2) c.round({track.x + 1, track.bottom() - h, 6, h}, 2.5, ar::isCarrier(v, op) ? color : Color(t.muted));
            const double y = track.y + track.h * std::min(1., o.volume / 80.); // its volume
            c.line(track.x - 3, y, track.right() + 3, y, t.cream, 1.5);
            c.text({track.x - 10, p.bottom() - 20, 28, 13}, o.multiple < 1 ? "x\xc2\xbd" : "x" + std::to_string(int(o.multiple)), 10.5, t.cream, Font::Regular, Align::Center);
        }
    }
    c.round(wave, 3, t.pit);
    drawArcadeWave(c, wave, i);
    c.text({wave.x, p.bottom() - 24, 60, 18}, noteOf(i), 14, t.cream, Font::Bold);
    if (v.shape == ar::Voice::Pulse && v.on) c.text({wave.x + 64, p.bottom() - 24, 80, 18}, std::to_string(int(std::lround(v.duty * 100))) + "%", 11.5, t.muted);
    lamp(c, {p.right() - 66, p.bottom() - 24, 26, 17}, "L", v.left, color);
    lamp(c, {p.right() - 36, p.bottom() - 24, 26, 17}, "R", v.right, color);
}

void App::drawArcadeChips(Canvas& c, bool live) {
    const auto& t = theme();
    const Rect a = chipArea;
    const bool wide = shape == Shape::Wide;
    const Rect levels = wide ? Rect{a.right() - 200, a.y + 42, 190, 8} : Rect{a.right() - 130, a.y + 40, 120, 6};
    if (!live) {
        std::vector<const ar::Part*> parts; // the X68000 mixes its eight voices before its only chip for samples
        if (shown) for (const auto& p : shown->arcade.parts) if (parts.empty() || p.kind != ar::Kind::Msm6258 || parts.back()->kind != p.kind) parts.push_back(&p);
        const size_t n = parts.size();
        panel(c, a, n > 1 ? "SOUND CHIPS" : "SOUND CHIP", gold);
        if (wide) c.text({levels.x, a.y + 20, 80, 14}, "LEVEL", 10.5, t.muted, Font::Bold);
        const double each = wide ? 150 : (levels.x - a.x - 16) / double(std::clamp<size_t>(n, 1, 3));
        for (size_t k = 0; k < n && k < (wide ? 5u : 3u); ++k) {
            const auto& p = *parts[k];
            const double clock = p.kind == ar::Kind::Msm6258 ? 8e6 : p.clock;
            const Rect chip{a.x + 12 + double(k) * each, a.y + 24, each - 14, wide ? 40. : 38.};
            const int pins = int(chip.w / 11);
            for (int i = 0; i < pins; ++i) {
                const double x = chip.x + 6 + (chip.w - 16) * i / (pins - 1);
                c.gradient({x, chip.y, 4, 6}, 0xd8d8d0, 0x84847c);
                c.gradient({x, chip.bottom() - 6, 4, 6}, 0x84847c, 0xd8d8d0);
            }
            const Rect body{chip.x, chip.y + 5, chip.w, chip.h - 10};
            c.gradient(body, 0x3c3c40, 0x1c1c20, 2);
            c.text(body, ar::nameOf(p.kind), wide ? 13 : 10.5, 0xe0e0e4, Font::Mono, Align::Center);
            char text[40];
            if (clock < 1e5) std::snprintf(text, sizeof text, "%.0f kHz", clock / 1e3); else std::snprintf(text, sizeof text, "%.2f MHz", clock / 1e6);
            c.text({chip.x, chip.bottom() + 3, chip.w, 14}, text, 10.5, t.muted, Font::Regular, Align::Center);
        }
        if (wide && shown && n < 4) c.text({a.x + 20 + double(n) * each, a.y + 34, levels.x - a.x - 40 - double(n) * each, 18}, shown->arcade.system, 12.5, t.cream);
        return;
    }
    for (int i = 0; i < 2; ++i) meter(c, {levels.x, levels.y + i * (levels.h + 5), levels.w, levels.h}, (20 * std::log10(std::max(1e-4, double(view.peak[i]))) + 48) / 48, t.groove, mint);
}
}
