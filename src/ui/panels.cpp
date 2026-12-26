// What the chips are doing: the panels of SidReaper and PaulaReaper, moved by the tune
#include "ui/app.h"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr uint32_t red = 0xe58a7c, green = 0x94d995, yellow = 0xd5dc86, blue = 0x9c92e0, orange = 0xe09a56, violet = 0xc3a0ec, pink = 0xd58fc4;
constexpr double knobStart = .75 * pi, knobSweep = 1.5 * pi;

void waveIcon(Canvas& c, Rect r, int wave, Color color, double thickness = 1.8) {
    std::vector<Point> points;
    const auto at = [&](double x, double y) { points.push_back({r.x + x * r.w, r.y + y * r.h}); };
    switch (wave) {
    case 0: at(0, 1); at(.25, 0); at(.5, 1); at(.75, 0); at(1, 1); break;
    case 1: at(0, 1); at(.5, 0); at(.5, 1); at(1, 0); at(1, 1); break;
    case 2: at(0, 1); at(0, 0); at(.3, 0); at(.3, 1); at(.62, 1); at(.62, 0); at(.92, 0); at(.92, 1); break;
    default: {
        uint32_t seed = 77;
        for (int i = 0; i <= 14; ++i) { seed = seed * 1664525 + 1013904223; at(i / 14., (seed >> 16 & 255) / 255.); }
    }
    }
    c.polyline(points, color, thickness);
}
constexpr const char* waveNames[] = {"TRI", "SAW", "PULSE", "NOISE"};

double sidPitch(int freq, bool ntsc) { return freq > 0 ? 69 + 12 * std::log2(freq * (ntsc ? sr::ntscClock : sr::palClock) / 16777216 / 440) : -100; }

void bar(Canvas& c, Rect r, double level, Color groove, Color color) {
    c.round(r, r.h / 2, groove);
    if (level > .01) c.round({r.x, r.y, std::max(r.h, r.w * std::min(1., level)), r.h}, r.h / 2, color);
}
}

// --- parts ------------------------------------------------------------------------------------

void App::panel(Canvas& c, Rect r, const std::string& title, Color color) {
    const auto& t = theme();
    c.gradient(r, t.panelTop, t.panelBottom, 5);
    c.frame(r, 5, t.edge);
    if (!title.empty()) c.text({r.x + 10, r.y + 4, r.w - 14, 14}, title, 11, color, Font::Bold);
}
void App::button(Canvas& c, Rect r, const std::string& label, std::function<void()> action, bool active, Color color) {
    const auto& t = theme();
    const Color top = Color(t.panelTop).mix(0xffffff, .12), bottom = Color(t.panelTop).mix(0xffffff, .03);
    c.gradient(r, active ? color : top, active ? color.mix(0x000000, .25) : bottom, 3);
    c.frame(r, 3, active ? color : Color(t.edge).mix(0xffffff, .1));
    if (!label.empty()) c.text(r, label, 11.5, active ? Color(0x1a1714) : Color(t.cream), Font::Bold, Align::Center);
    buttons.push_back({r, std::move(action)});
}
void App::lamp(Canvas& c, Rect r, const std::string& label, bool on, Color color) {
    const auto& t = theme();
    c.gradient(r, on ? color : Color(t.panelTop).mix(0xffffff, .05), on ? color.mix(0x000000, .3) : Color(t.panelBottom).mix(0xffffff, .03), 3);
    c.frame(r, 3, on ? color.mix(0xffffff, .3) : Color(t.edge));
    c.text(r, label, r.w < 40 ? 9.5 : 10.5, on ? Color(0x1a1512) : Color(t.muted), Font::Bold, Align::Center);
}
void App::segments(Canvas& c, Rect r, const std::vector<std::string>& names, int chosen, Color color, std::function<void(int)> action) {
    const auto& t = theme();
    c.round(r, 3, t.groove);
    const double w = r.w / double(names.size());
    for (int i = 0; i < int(names.size()); ++i) {
        const Rect s{r.x + i * w + 1, r.y + 1, w - 2, r.h - 2};
        if (i == chosen) c.gradient(s, color, color.mix(0x000000, .3), 2.5);
        c.text(s, names[size_t(i)], 10, i == chosen ? Color(0x1a1512) : Color(t.muted), Font::Bold, Align::Center);
        buttons.push_back({{s.x, s.y - 4, s.w, s.h + 8}, [action, i] { action(i); }});
    }
}
void App::knob(Canvas& c, double cx, double cy, double radius, double v, double zero, Color color, const std::string& label, const std::string& text) {
    const auto& t = theme();
    v = std::clamp(v, 0., 1.);
    const double track = radius + (radius > 20 ? 5 : 3.5), thick = radius > 20 ? 3.5 : 2.6, w = 2 * radius + 34;
    if (!label.empty()) c.text({cx - w / 2, cy - track - 17, w, 13}, label, 10.5, t.muted, Font::Bold, Align::Center);
    c.arc(cx, cy, track, knobStart, knobStart + knobSweep, t.groove, thick);
    const double from = std::min(v, zero), to = std::max(v, zero);
    if (to - from > .002) c.arc(cx, cy, track, knobStart + knobSweep * from, knobStart + knobSweep * to, color, thick);
    c.circle(cx, cy + 1.5, radius + .5, Color(0x000000, .45f));
    c.ball(cx, cy, radius, Color(t.panelTop).mix(0xffffff, .3), Color(t.panelBottom).mix(0x000000, .1));
    c.ball(cx, cy, radius - 2.5, Color(t.panelTop).mix(0xffffff, .1), t.panelTop);
    const double a = knobStart + knobSweep * v;
    c.line(cx + std::cos(a) * radius * .35, cy + std::sin(a) * radius * .35, cx + std::cos(a) * (radius - 1.5), cy + std::sin(a) * (radius - 1.5), t.cream, radius > 20 ? 3 : 2.2);
    if (!text.empty()) c.text({cx - w / 2, cy + radius + 6, w, 13}, text, 11, t.cream, Font::Regular, Align::Center);
}

void App::dial(Canvas& c, double cx, double cy, double radius, double& value, double low, double high, Color color, const std::string& label, const std::string& text, bool idle) {
    knob(c, cx, cy, radius, (value - low) / (high - low), low < 0 ? .5 : 0, idle ? Color(theme().dim) : color, label, text);
    const auto from = std::make_shared<std::pair<double, double>>(-1, 0); // where the drag began, and with what
    sliders.push_back({{cx - radius - 12, cy - radius - 20, 2 * radius + 24, 2 * radius + 42}, [this, from, low, high, v = &value](double, double y) {
        if (from->first < 0) *from = {y, *v};
        *v = std::clamp(from->second + (from->first - y) / 140 * (high - low), low, high);
        player.apply(settings);
    }});
}

void App::rainbow(Canvas& c, double x, double y, double size) {
    constexpr uint32_t colors[] = {0xc8473c, 0xe08a3c, 0xe0d04c, 0x58a858, 0x4a6ed0};
    for (int i = 0; i < 5; ++i) c.fill({x, y + i * size / 5, size * .75, size / 6.4}, colors[i]);
}
// The ball that bounced over every Amiga in the shops
void App::ball(Canvas& c, double x, double y, double radius) {
    const double tilt = -.28;
    const auto at = [&](double longitude, double latitude) {
        const double u = std::sin(longitude) * std::cos(latitude), w = std::sin(latitude);
        return Point{x + radius * (u * std::cos(tilt) - w * std::sin(tilt)), y + radius * (u * std::sin(tilt) + w * std::cos(tilt))};
    };
    c.circle(x + 2, y + 2, radius, Color(0x000000, .45f));
    c.circle(x, y, radius, 0xf4f4f4);
    for (int row = 0; row < 8; ++row)
        for (int column = -5; column < 4; ++column) {
            if ((row + column) & 1) continue;
            const double turn = .35, west = std::clamp((column + turn) * pi / 8, -pi / 2, pi / 2), east = std::clamp((column + 1 + turn) * pi / 8, -pi / 2, pi / 2);
            if (east <= west) continue;
            const double north = (row - 4) * pi / 8, south = north + pi / 8;
            std::vector<Point> points;
            for (int i = 0; i <= 4; ++i) points.push_back(at(west + (east - west) * i / 4, north));
            for (int i = 1; i <= 4; ++i) points.push_back(at(east, north + (south - north) * i / 4));
            for (int i = 1; i <= 4; ++i) points.push_back(at(east + (west - east) * i / 4, south));
            for (int i = 1; i < 4; ++i) points.push_back(at(west, south + (north - south) * i / 4));
            c.polygon(points, 0xe0261c);
        }
}

void App::logo(Canvas& c, double x, double y, double size) {
    if (c64()) rainbow(c, x, y, size);
    else if (arcade()) joystick(c, x, y, size);
    else ball(c, x + size / 2, y + size / 2, size / 2);
}

Canvas App::cover(int size) {
    Canvas c;
    c.resize(size, size, size / 256.);
    const auto& t = theme();
    c.gradient({0, 0, 257, 257}, t.border, t.screen);
    c.round({14, 14, 228, 228}, 10, t.screen);
    logo(c, c64() ? 86 : 73, 52, 110);
    const std::string name = !shown ? "CHIPPLAYER" : c64() ? "COMMODORE 64" : arcade() ? "SOUND CHIPS" : "AMIGA";
    c.text({20, 184, 216, 28}, name, 22, t.bright, Font::Bold, Align::Center);
    if (shown) c.text({24, 211, 208, 18}, shown->format, 12, t.text, Font::Mono, Align::Center);
    return c;
}

// --- the top ------------------------------------------------------------------------------------

void App::drawHeader(Canvas& c) {
    const auto& t = theme();
    const Rect h = header;
    c.gradient(h, Color(t.panelTop).mix(0xffffff, .05), t.panelBottom);
    c.line(0, h.bottom(), W, h.bottom(), Color(t.back).mix(0x000000, .5), 1.5);
    const std::string title = shown ? shown->title : "ChipPlayer";
    std::string more;
    const auto add = [&](const std::string& s) { if (!s.empty()) more += (more.empty() ? "" : "  \xc2\xb7  ") + s; };
    if (shown) { add(shown->author); add(shown->released); add(shown->format); } else more = "Tunes of computers, consoles and arcades";
    Color ink = t.muted;
    if (!message.empty()) { more = message; ink = orange; }

    if (shape == Shape::Wide) {
        logo(c, 14, c64() ? 14 : 9, c64() ? 35 : 44);
        const double x = c64() ? 50 : 68;
        c.text({x, 8, 230, 30}, "CHIPPLAYER", 27, t.cream, Font::Bold);
        const auto link = [&](double y, const char* label, std::function<void()> action) {
            const Rect r{226, y, 90, 17};
            c.text(r, label, 11, orange, Font::Bold, Align::Right);
            c.line(r.right() - Canvas::textWidth(label, 11, Font::Bold), y + 15.5, r.right(), y + 15.5, Color(orange, .6f));
            buttons.push_back({r, std::move(action)});
        };
        const int links = int(platform.hasDiscussions()) + int(platform.hasAbout());
        c.text({226, links > 1 ? 4. : 14., links ? 90. : 84., links > 1 ? 16. : 20.}, "v" CHIPPLAYER_VERSION, 12, t.muted, Font::Mono, Align::Right);
        if (platform.hasDiscussions()) link(links > 1 ? 22 : 37, "DISCUSSIONS", [this] { platform.discussions(); });
        c.text({x + 1, 38, 230, 16}, !shown ? "SID, PAULA AND FM" : c64() ? "SOUND INTERFACE DEVICE" : arcade() ? "ARCADES AND COMPUTERS" : "THE AMIGA'S SOUND CHIP", 11, t.muted, Font::Bold);
        if (platform.hasAbout()) link(links > 1 ? 41 : 37, "REPORT ABUSE", [this] { platform.reportAbuse(); });
        const Rect box{320, 10, scopeBox.x - 332, 26};
        c.round(box, 3, t.screen);
        c.frame(box, 3, t.border);
        c.text({box.x + 8, box.y, box.w - 16, box.h}, title, 14, t.bright, Font::Mono);
        c.text({box.x + 2, 41, box.w - 4, 16}, more, 12, ink);
        return;
    }
    logo(c, 9, h.h / 2 - (c64() ? 13 : 14), c64() ? 26 : 28);
    double edge = shape == Shape::Short ? tabs.x : W;
    const auto link = [&](const char* above, const char* below, std::function<void()> action) {
        const Rect r{edge - 62, 0, 56, h.h};
        c.text({r.x, h.h / 2 - (*below ? 13 : 6.5), r.w, 13}, above, 10.5, orange, Font::Bold, Align::Center);
        c.text({r.x, h.h / 2, r.w, 13}, below, 10.5, orange, Font::Bold, Align::Center);
        buttons.push_back({r, std::move(action)});
        edge -= 58;
    };
    if (platform.hasAbout()) link("REPORT", "ABUSE", [this] { platform.reportAbuse(); });
    if (platform.hasDiscussions()) link("DISCUSS", "", [this] { platform.discussions(); });
    const double w = edge - 56;
    c.text({44, h.h / 2 - 19, w, 21}, shown ? title : title + " " CHIPPLAYER_VERSION, 15.5, t.cream, Font::Bold);
    c.text({44, h.h / 2 + 2, w, 16}, more, 11.5, ink);
    const char* const names[] = {"PLAYER", "TUNES"};
    for (int i = 0; i < 2; ++i)
        button(c, {tabs.x + i * (tabs.w + 4) / 2, tabs.y, (tabs.w - 4) / 2, tabs.h}, names[i], [this, i] { setFocus(Field::None); page = Page(i); }, int(page) == i, t.voice[1]);
}

void App::drawScope(Canvas& c) {
    const auto& t = theme();
    const Rect s = scopeBox.inset(4);
    c.line(s.x, s.y + s.h / 2, s.right(), s.y + s.h / 2, Color(t.border, .7f));
    const double gain = std::clamp(.8 / std::max(.05, double(std::max(view.peak[0], view.peak[1]))), 1., 4.);
    for (int side = view.stereo ? 1 : 0; side >= 0; --side) {
        std::vector<Point> trace;
        for (int i = 0; i < player::View::scopeSize; i += 2)
            trace.push_back({s.x + s.w * i / (player::View::scopeSize - 2), s.y + s.h / 2 - std::clamp(double(view.scope[side][i]) * gain, -1., 1.) * s.h / 2});
        c.polyline(trace, side ? t.right : t.left, 1.4);
    }
}

// The registers of the SID, or what each voice of Paula is set to
void App::drawStatus(Canvas& c) {
    const auto& t = theme();
    const double x = statusBox.x + 7, w = statusBox.w - 10, size = std::min(10.5, w / 21.2);
    char text[64];
    for (int row = 0; row < 4; ++row) {
        const Rect r{x, statusBox.y + 3 + row * 11., w, 11};
        if (c64()) {
            const uint8_t* g = view.regs[0].data() + row * 7;
            if (row < 3) std::snprintf(text, sizeof text, "%d  %02X %02X %02X %02X %02X %02X %02X", row + 1, g[0], g[1], g[2], g[3], g[4], g[5], g[6]);
            else std::snprintf(text, sizeof text, "F  %02X %02X %02X %02X  E %02X%02X%02X", g[0], g[1], g[2], g[3], view.envelope[0][0], view.envelope[0][1], view.envelope[0][2]);
            c.text(r, text, size, t.voice[row], Font::Mono);
        } else if (arcade()) { // what the first eight voices play
            for (int half = 0; half < 2; ++half) {
                const int i = row + 4 * half;
                if (i >= channels()) break;
                std::snprintf(text, sizeof text, "%d %-4s %3d", i + 1, noteOf(i).c_str(), int(std::lround(levelOf(i) * 99)));
                c.text({r.x + w / 2 * half, r.y, w / 2, r.h}, text, size, t.voice[row], Font::Mono);
            }
        } else {
            const auto& p = view.ports[size_t(row)];
            if (p.active) std::snprintf(text, sizeof text, "%d  SMP %-3d PER %-5.0f VOL %d", row + 1, p.slot + 1, double(p.period), p.volume);
            else std::snprintf(text, sizeof text, "%d  -", row + 1);
            c.text(r, text, size, p.active ? t.bright : t.text, Font::Mono);
        }
    }
}

// --- voices ----------------------------------------------------------------------------------------

int App::channels() const {
    if (!shown) return 3;
    return std::max(1, int(shown->channels.size()));
}

Rect App::cell(int i, bool& large) const {
    const int n = channels(), usual = theme().voices;
    const Rect a = voicesArea;
    if (arcade() && shape == Shape::Wide && n <= 10) { // two columns, the first one filled first
        large = true;
        const int rows = std::max(2, (n + 1) / 2);
        const double w = (a.w - 6) / 2, h = (a.h + 6) / rows;
        return {a.x + i / rows * (w + 6), a.y + i % rows * h, w, h - 6};
    }
    if (shape == Shape::Wide && n <= usual) {
        large = true;
        const double step = (a.h + 6) / usual;
        return {a.x, a.y + i * step, a.w, step - 6};
    }
    large = false;
    int columns = 1;
    const double least = shape == Shape::Wide ? 46 : 40, gap = n > 16 ? 3 : 5;
    while (columns < 8 && (a.h + gap) / std::ceil(n / double(columns)) - gap < least && a.w / (columns + 1) > 105) ++columns;
    const int rows = (n + columns - 1) / columns;
    const double w = (a.w + gap) / columns, h = std::min((a.h + gap) / rows, 126.);
    return {a.x + (i % columns) * w, a.y + (i / columns) * h, w - gap, h - gap};
}

double App::levelOf(int i) const {
    if (c64()) return i < 9 ? view.envelope[size_t(i / 3)][size_t(i % 3)] / 255. : 0;
    if (arcade()) return arcadeVoice(i).level;
    const auto& p = view.ports[size_t(i)];
    return p.active ? p.volume / 64. : 0;
}
std::string App::noteOf(int i) const {
    if (!shown) return "";
    if (c64()) {
        const auto* r = &view.regs[size_t(i / 3)][size_t(i % 3 * 7)];
        const int freq = r[0] | r[1] << 8;
        return freq && (r[4] & 0xf0) && levelOf(i) > .02 ? noteName(sidPitch(freq, shown->sid.info.ntsc)) : "";
    }
    if (arcade()) { const auto& v = arcadeVoice(i); return levelOf(i) > .15 && v.shape != ar::Voice::Noise && v.shape != ar::Voice::Sample ? noteName(v.pitch) : ""; }
    const auto& p = view.ports[size_t(i)];
    const auto& slots = shown->module.slots.slots;
    if (p.slot < 0 || size_t(p.slot) >= slots.size() || p.period <= 0 || !p.volume) return "";
    return noteName(60 + 12 * std::log2(shown->module.recording.clock() / p.period / slots[size_t(p.slot)].rate));
}

void App::drawVoice(Canvas& c, int i, bool live) {
    if (i >= 64) return;
    bool large = false;
    const Rect r = cell(i, large);
    if (r.h < 12) return;
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    if (!live) {
        c.gradient(r, t.panelTop, t.panelBottom, large ? 5 : 4);
        c.frame(r, large ? 5 : 4, t.edge);
        c.round({r.x, r.y, 4, r.h}, 2, color);
    }
    if (large && c64()) drawSidVoice(c, r, i, live);
    else if (large && arcade()) drawArcadeVoice(c, r, i, live);
    else if (large) drawPaulaVoice(c, r, i, live);
    else drawSmallVoice(c, r, i, live);
}

// The wave as the registers describe it, as loud as the envelope makes it
void App::drawSidWave(Canvas& c, Rect r, int i) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const double middle = r.y + r.h / 2;
    c.line(r.x + 3, middle, r.right() - 3, middle, Color(t.muted, .25f));
    if (i >= 9) return;
    const auto* g = &view.regs[size_t(i / 3)][size_t(i % 3 * 7)];
    const int freq = g[0] | g[1] << 8, pulse = g[2] | (g[3] & 15) << 8, wave = g[4] >> 4;
    const double level = levelOf(i);
    if (!shown || !wave || !freq || level < .005 || (g[4] & sr::Test)) return;
    const double hz = freq * (shown->sid.info.ntsc ? sr::ntscClock : sr::palClock) / 16777216, turns = std::clamp(hz * .016, .6, 60.);
    const int steps = int(std::clamp(r.w * unit / 1.5, 60., 500.));
    std::vector<Point> points;
    const auto seed = uint32_t(time * 50) * 7919u;
    for (int k = 0; k <= steps; ++k) {
        const double x = turns * k / steps, phase = x - std::floor(x);
        double y = 1;
        if (wave & 1) y = std::min(y, phase < .5 ? 2 * phase : 2 - 2 * phase);
        if (wave & 2) y = std::min(y, phase);
        if (wave & 4) y = std::min(y, phase * 4096 >= pulse ? 1. : 0.);
        if (wave & 8) {
            uint32_t n = uint32_t(x * 16) + seed;
            n = (n ^ n >> 13) * 1540483477u;
            y = std::min(y, (n >> 8 & 255) / 255.);
        }
        points.push_back({r.x + 4 + (r.w - 8) * k / steps, middle - (2 * y - 1) * level * (r.h / 2 - 5)});
    }
    c.polyline(points, color, 1.4);
}

// The envelope the chip will produce, with its exponential decay, on a time axis that favours short times.
void App::drawEnvelope(Canvas& c, Rect r, int ad, int sr, int level, Color color) {
    static constexpr double attackMs[] = {2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000};
    const double sustain = (sr >> 4) / 15.;
    const auto span = [](double ms) { return std::pow(ms, .3); };
    const double a = span(attackMs[ad >> 4]), d = span(3 * attackMs[ad & 15]), s = 4, rel = span(3 * attackMs[sr & 15]);
    const Rect in = r.inset(5);
    const double wide = in.w / std::max(a + d + s + rel, 24.);
    std::vector<Point> points;
    const auto at = [&](double x, double y) { points.push_back({in.x + x * wide, in.bottom() - y * in.h}); };
    const auto fall = [&](double from, double start, double to, double width) {
        for (int i = 1; i <= 16; ++i) {
            const double k = i / 16.;
            at(from + width * k, to + (start - to) * (std::exp(-4 * k) - std::exp(-4.)) / (1 - std::exp(-4.)));
        }
    };
    at(0, 0); at(a, 1);
    fall(a, 1, sustain, d);
    at(a + d + s, sustain);
    fall(a + d + s, sustain, 0, rel);
    auto area = points;
    area.push_back({points.back().x, in.bottom()});
    c.polygon(area, Color(color.rgb, .18f));
    c.polyline(points, color, 1.6);
    if (level > 0) {
        const double y = in.bottom() - level / 255. * in.h;
        c.line(in.x, y, in.right(), y, Color(0xffffff, .45f), 1);
    }
}

void App::drawSidVoice(Canvas& c, Rect p, int i, bool live) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const bool silent = player.muted(i);
    const Rect waveBox{p.x + 298, p.y + 20, p.w - 762, 94}, envelopeBox{p.right() - 222, p.y + 20, 212, 94};
    if (!live) {
        c.text({p.x + 10, p.y + 5, 48, 14}, "VOICE", 10, t.muted, Font::Bold, Align::Center);
        c.text({p.x + 10, p.y + 18, 48, 36}, std::to_string(i + 1), 30, silent ? Color(t.dim) : color, Font::Bold, Align::Center);
        drawMuteSolo(c, {p.x + 10, p.y + 56, 48, 20}, i);
        if (i < sr::voices && !ownStereo())
            segments(c, {p.x + 10, p.y + 80, 48, 14}, {"L", "C", "R"}, settings.dual.on ? int(settings.dual.side[size_t(i)]) : -1, pink, [this, i](int side) {
                settings.dual.side[size_t(i)] = player::Side(side);
                if (side != int(player::Side::Both)) settings.dual.on = true;
                changed();
            });
        const auto title = [&](double x, const char* text) { c.text({x, p.y + 4, 100, 14}, text, 10.5, color, Font::Bold); };
        title(p.x + 72, "WAVEFORM"); title(waveBox.x + 2, "SHAPE"); title(p.right() - 456, "PITCH"); title(p.right() - 356, "ENVELOPE");
        for (double x : {p.x + 290, p.right() - 464, p.right() - 364}) c.line(x, p.y + 8, x, p.bottom() - 8, Color(0x000000, .35f));
        c.round(waveBox, 3, t.pit);
        c.round(envelopeBox, 3, t.pit);
        const char* const names[] = {"A", "D", "S", "R"};
        for (int k = 0; k < 4; ++k) {
            const double x = p.right() - 354 + k * 30.;
            c.text({x, p.y + 20, 28, 13}, names[k], 10.5, t.muted, Font::Bold, Align::Center);
            c.round({x + 11, p.y + 36, 6, 60}, 3, t.groove);
        }
        return;
    }
    const auto* g = &view.regs[size_t(i / 3)][size_t(i % 3 * 7)];
    const int freq = g[0] | g[1] << 8, pulse = g[2] | (g[3] & 15) << 8;
    bar(c, {p.x + 12, p.y + 98, 34, 6}, levelOf(i), t.groove, color);
    c.circle(p.x + 54, p.y + 101, 3, g[4] & sr::Gate ? Color(0xff5040) : Color(0x4a2a24));
    for (int w = 0; w < 4; ++w) {
        const bool on = g[4] >> (4 + w) & 1;
        const Rect r{p.x + 70 + w * 54., p.y + 20, 51, 54};
        c.gradient(r, on ? color : Color(0x463f36), on ? color.mix(0x000000, .3) : Color(0x342f28), 4);
        c.frame(r, 4, on ? color.mix(0xffffff, .35) : Color(0x5f5749));
        const Color ink = on ? Color(0x1a1512) : Color(t.muted);
        waveIcon(c, {r.x + 11, r.y + 11, r.w - 22, 17}, w, ink);
        c.text({r.x, r.y + 34, r.w, 14}, waveNames[w], 10.5, ink, Font::Bold, Align::Center);
    }
    const std::pair<const char*, bool> flags[] = {{"SYNC", (g[4] & sr::Sync) != 0}, {"RING", (g[4] & sr::Ring) != 0}, {"TEST", (g[4] & sr::Test) != 0}, {"GATE", (g[4] & sr::Gate) != 0},
                                                  {"FILT", (view.regs[size_t(i / 3)][23] >> (i % 3) & 1) != 0}};
    for (int k = 0; k < 5; ++k) lamp(c, {p.x + 70 + k * 43.2, p.y + 86, 40, 22}, flags[k].first, flags[k].second, color);
    drawSidWave(c, waveBox, i);
    const double pitch = sidPitch(freq, shown && shown->sid.info.ntsc);
    knob(c, p.right() - 436, p.y + 62, 16, (pitch - 12) / 108, 0, color, "NOTE", noteOf(i));
    knob(c, p.right() - 388, p.y + 62, 16, pulse / 4095., .5, color, "PULSE", std::to_string(pulse));
    const int values[] = {g[5] >> 4, g[5] & 15, g[6] >> 4, g[6] & 15};
    for (int k = 0; k < 4; ++k) {
        const double x = p.right() - 354 + k * 30. + 11, y = p.y + 92 - values[k] / 15. * 52;
        c.round({x + 1.5, y, 3, p.y + 95 - y}, 1.5, color);
        c.gradient({x - 6, y - 4.5, 18, 9}, 0xe0d6be, 0x8f8571, 2);
        c.line(x - 4, y, x + 10, y, 0x3a342c, 1);
        c.text({x - 11, p.y + 100, 28, 13}, std::to_string(values[k]), 11, t.cream, Font::Regular, Align::Center);
    }
    drawEnvelope(c, envelopeBox, g[5], g[6], view.envelope[size_t(i / 3)][size_t(i % 3)], color);
}

void App::drawSample(Canvas& c, Rect r, int slot, Color color) {
    const auto& t = theme();
    const double middle = r.y + r.h / 2;
    c.line(r.x + 3, middle, r.right() - 3, middle, Color(t.muted, .25f));
    if (!shown || slot < 0 || size_t(slot) >= shown->module.slots.slots.size()) return;
    const auto& s = shown->module.slots.slots[size_t(slot)];
    const size_t n = s.data.size();
    if (!n) return;
    const Rect in{r.x + 3, r.y + 3, r.w - 6, r.h - 6};
    const auto x = [&](double at) { return in.x + in.w * at / double(n); };
    const auto y = [&](int value) { return middle - value * in.h / 256; };
    if (s.loopLength) {
        c.fill({x(s.loopStart), r.y + 1, std::max(1., x(double(s.loopStart) + s.loopLength) - x(s.loopStart)), r.h - 2}, Color(color.rgb, .10f));
        for (double at : {double(s.loopStart), double(s.loopStart) + s.loopLength}) c.fill({std::clamp(x(at) - .5, r.x + 1, r.right() - 2), r.y + 1, 1, r.h - 2}, Color(color.rgb, .55f));
    }
    if (n <= 400) { // the steps of the chip itself
        std::vector<Point> points;
        for (size_t i = 0; i < n; ++i) { points.push_back({x(double(i)), y(s.data[i])}); points.push_back({x(double(i + 1)), y(s.data[i])}); }
        c.polyline(points, color, 1.3);
        return;
    }
    // The outline as one shape: far cheaper than a bar for every column
    const int columns = std::max(1, int(in.w));
    std::vector<Point> top, bottom;
    for (int k = 0; k < columns; ++k) {
        const size_t from = n * size_t(k) / size_t(columns), to = std::max(from + 1, n * size_t(k + 1) / size_t(columns)), by = std::max<size_t>(1, (to - from) / 48);
        int low = 127, high = -128;
        for (size_t i = from; i < to; i += by) { low = std::min(low, int(s.data[i])); high = std::max(high, int(s.data[i])); }
        const double up = y(high), down = std::max(up + 1, y(low));
        top.push_back({in.x + k, up}); top.push_back({in.x + k + 1, up});
        bottom.push_back({in.x + k, down}); bottom.push_back({in.x + k + 1, down});
    }
    top.insert(top.end(), bottom.rbegin(), bottom.rend());
    c.polygon(top, Color(color.rgb, .85f));
}

// The next moments of what the voice reads from the memory, as loud as it plays them
void App::drawSampleWave(Canvas& c, Rect r, int i, Color color) {
    const auto& t = theme();
    const double middle = r.y + r.h / 2;
    c.line(r.x + 3, middle, r.right() - 3, middle, Color(t.muted, .25f));
    const auto& p = view.ports[size_t(i)];
    if (!shown || p.slot < 0 || !p.volume || p.period <= 0) return;
    const auto& s = shown->module.slots.slots[size_t(p.slot)];
    const size_t n = s.data.size();
    if (!n) return;
    const double count = .012 * shown->module.recording.clock() / p.period;
    const bool wave = s.loopLength && s.loopLength <= 512 && !s.loopStart; // these stand still
    const int steps = int(std::clamp(count, 2., 400.));
    std::vector<Point> points;
    for (int k = 0; k <= steps; ++k) {
        size_t at = size_t(wave ? 0 : p.position) + size_t(count * k / steps);
        if (at >= n) {
            if (!s.loopLength) break;
            at = s.loopStart + (at - s.loopStart) % s.loopLength;
        }
        points.push_back({r.x + 4 + (r.w - 8) * k / steps, middle - s.data[std::min(at, n - 1)] / 128. * p.volume / 64. * (r.h / 2 - 4)});
    }
    c.polyline(points, color, 1.4);
}

// M and S, as on a mixer
void App::drawMuteSolo(Canvas& c, Rect r, int i) {
    const double w = (r.w - 2) / 2;
    button(c, {r.x, r.y, w, r.h}, "M", [this, i] { player.mute(i, !player.mutes(i)); }, player.mutes(i), 0xf0604c);
    button(c, {r.x + w + 2, r.y, w, r.h}, "S", [this, i] { player.solo(i, !player.soloed(i)); }, player.soloed(i), 0xf5d442);
    if (!big) return;                           // a finger needs more room than the picture has: the rest around them does the same
    buttons.push_back({{r.x - 6, r.y - 8, w + 7, r.h + 14}, [this, i] { player.mute(i, !player.mutes(i)); }});
    buttons.push_back({{r.x + w + 1, r.y - 8, w + 9, r.h + 14}, [this, i] { player.solo(i, !player.soloed(i)); }});
}

void App::drawPaulaVoice(Canvas& c, Rect p, int i, bool live) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const bool silent = player.muted(i);
    const Rect sampleBox{p.x + 72, p.y + 20, 330, 56}, nameBox{p.x + 72, p.y + 80, 330, 18}, waveBox{p.x + 612, p.y + 20, p.w - 622, 78};
    if (!live) {
        c.text({p.x + 10, p.y + 5, 48, 14}, "VOICE", 10, t.muted, Font::Bold, Align::Center);
        c.text({p.x + 10, p.y + 18, 48, 36}, std::to_string(i + 1), 30, silent ? Color(t.dim) : color, Font::Bold, Align::Center);
        drawMuteSolo(c, {p.x + 10, p.y + 58, 48, 20}, i);
        const auto title = [&](double x, const char* text) { c.text({x, p.y + 4, 100, 14}, text, 10.5, color, Font::Bold); };
        title(p.x + 74, "SAMPLE"); title(p.x + 422, "PITCH"); title(p.x + 484, "LEVEL"); title(waveBox.x + 2, "SHAPE");
        for (double x : {412., 602.}) c.line(p.x + x, p.y + 8, p.x + x, p.bottom() - 8, Color(0x000000, .35f));
        for (const auto& r : {sampleBox, nameBox, waveBox}) c.round(r, 3, t.pit);
        if (channels() > pr::voices) return;
        const auto from = std::make_shared<std::pair<double, double>>(-1, 0);
        sliders.push_back({{p.x + 540, p.y + 18, 54, p.h - 20}, [this, i, from](double, double y) { // PAN
            if (from->first < 0) *from = {y, view.ports[size_t(i)].pan};
            else if (std::abs(from->first - y) > 2) settings.pan[size_t(i)] = std::clamp(from->second + (from->first - y) / 70, -1., 1.);
            player.apply(settings);
        }});
        return;
    }
    const auto& v = view.ports[size_t(i)];
    bar(c, {p.x + 12, p.y + 88, 44, 6}, levelOf(i), t.groove, color);
    drawSample(c, sampleBox, v.slot, color);
    if (shown && v.slot >= 0) {
        const auto& s = shown->module.slots.slots[size_t(v.slot)];
        c.fill({sampleBox.x + 3 + (sampleBox.w - 6) * std::clamp(v.position / double(std::max<size_t>(1, s.data.size())), 0., 1.), sampleBox.y + 1, 1.5, sampleBox.h - 2}, Color(0xffffff, .9f));
        char size[24];
        std::snprintf(size, sizeof size, s.data.size() < 1000 ? "%.0f" : "%.1fK", s.data.size() < 1000 ? double(s.data.size()) : double(s.data.size()) / 1024);
        c.text({nameBox.x + 8, nameBox.y, 40, 18}, std::to_string(v.slot + 1), 11.5, color, Font::Bold);
        c.text({nameBox.x + 42, nameBox.y, nameBox.w - 100, 18}, s.name.empty() ? s.loopLength && s.data.size() <= 512 ? "Waveform" : "Sample" : s.name, 11.5, t.cream);
        c.text({nameBox.right() - 56, nameBox.y, 48, 18}, size, 11, t.muted, Font::Regular, Align::Right);
    }
    const double pitch = v.period > 0 ? std::log2(1712. / v.period) / 4 : 0; // C-0 to C-4 in the trackers' counting
    knob(c, p.x + 446, p.y + 58, 16, v.active ? pitch : 0, 0, color, noteOf(i), v.active ? std::to_string(int(std::lround(v.period))) : "-");
    knob(c, p.x + 508, p.y + 58, 16, levelOf(i), 0, color, "VOLUME", std::to_string(v.active ? v.volume : 0));
    const int side = int(std::lround(v.pan * 100));
    knob(c, p.x + 566, p.y + 58, 16, .5 + v.pan / 2, .5, color, "PAN", side ? (side < 0 ? "L" : "R") + std::to_string(std::abs(side)) : "C");
    drawSampleWave(c, waveBox, i, color);
}

// For phones, and for tunes with many voices
void App::drawSmallVoice(Canvas& c, Rect r, int i, bool live) {
    const auto& t = theme();
    const Color color = t.voice[i % t.voices];
    const bool silent = player.muted(i), tiny = r.w < 150, roomy = r.h >= 66, mixer = r.h >= 36; // room for M and S
    const double label = mixer ? big ? 52 : 44 : tiny ? 24 : 38, right = tiny ? 0 : 46;
    const double under = roomy ? 24 : 0;
    const Rect box{r.x + label + 4, r.y + 4, r.w - label - right - 8, r.h - 8 - under};
    const double number = std::min(mixer ? (r.h - 20) * .72 : r.h * .55, tiny ? 13. : 22.);
    if (!live) {
        c.text({r.x + 5, r.y + 2, label - 4, r.h - (mixer ? 27 : 14)}, std::to_string(i + 1), number, silent ? Color(t.dim) : color, Font::Bold, Align::Center);
        c.round(box, 3, t.pit);
        if (mixer) { drawMuteSolo(c, {r.x + 7, r.bottom() - 25, label - 6, 16}, i); return; }
        buttons.push_back({r, [this, i] { player.mute(i, !player.mutes(i)); }});
        if (silent) c.text({r.x + 5, r.bottom() - 26, label - 4, 12}, "OFF", 9, t.muted, Font::Bold, Align::Center);
        return;
    }
    bar(c, {r.x + 8, r.bottom() - (mixer ? 7 : 11), label - 8, mixer ? 3. : 5.}, levelOf(i), t.groove, color);
    if (c64()) drawSidWave(c, box, i);
    else if (arcade()) {
        drawArcadeWave(c, box, i);
        if (roomy) c.text({box.x + 2, box.bottom() + 5, box.w - 4, 16}, arcadeName(i), 11.5, t.cream);
        else c.text({box.x + 5, box.y + 1, box.w - 8, 12}, arcadeName(i), 9.5, Color(color.rgb, .8f), Font::Bold);
    } else {
        const auto& v = view.ports[size_t(i)];
        drawSample(c, box, v.slot, silent ? Color(t.dim) : color);
        if (shown && v.slot >= 0) {
            const auto& s = shown->module.slots.slots[size_t(v.slot)];
            c.fill({box.x + 3 + (box.w - 6) * std::clamp(v.position / double(std::max<size_t>(1, s.data.size())), 0., 1.), box.y + 1, 1.5, box.h - 2}, Color(0xffffff, .9f));
            if (roomy) c.text({box.x + 2, box.bottom() + 5, box.w - 4, 16}, s.name.empty() ? "Sample " + std::to_string(v.slot + 1) : s.name, 11.5, t.cream);
        }
    }
    if (!tiny) {
        const Rect text{r.right() - right, r.y, right - 4, r.h - under};
        const auto note = noteOf(i);
        c.text({text.x, text.y + text.h / 2 - 16, text.w, 16}, note, 13, t.cream, Font::Bold, Align::Center);
        std::string value;
        if (c64()) { if (i < 9 && !note.empty()) { char hex[8]; std::snprintf(hex, sizeof hex, "%02X%02X", view.regs[size_t(i / 3)][size_t(i % 3 * 7 + 5)], view.regs[size_t(i / 3)][size_t(i % 3 * 7 + 6)]); value = hex; } }
        else if (arcade()) value = levelOf(i) > .15 ? std::to_string(int(std::lround(levelOf(i) * 99))) : "";
        else if (view.ports[size_t(i)].active) value = std::to_string(view.ports[size_t(i)].volume);
        c.text({text.x, text.y + text.h / 2 + 1, text.w, 14}, value, 10.5, t.muted, Font::Mono, Align::Center);
    }
    if (c64() && roomy && i < 9) {
        const auto* g = &view.regs[size_t(i / 3)][size_t(i % 3 * 7)];
        const char* const names[] = {"SYNC", "RING", "TEST", "GATE", "FILT"};
        const double w = (r.right() - 4 - box.x) / 9;
        for (int k = 0; k < 9; ++k) {
            const Rect b{box.x + k * w, box.bottom() + 5, w - 3, 18};
            if (k >= 4) {
                const bool on = k == 8 ? view.regs[size_t(i / 3)][23] >> (i % 3) & 1 : k == 7 ? g[4] & sr::Gate : k == 6 ? g[4] & sr::Test : k == 5 ? g[4] & sr::Ring : g[4] & sr::Sync;
                lamp(c, b, names[k - 4], on, color);
            } else {
                const bool on = g[4] >> (4 + k) & 1;
                lamp(c, b, "", on, color);
                waveIcon(c, {b.x + b.w / 2 - 9, b.y + 5, 18, 8}, k, on ? Color(0x1a1512) : Color(t.muted), 1.4);
            }
        }
    }
}

// --- the chip and what surrounds it ---------------------------------------------------------------------

void App::drawChip(Canvas& c, bool live) { if (c64()) drawSidChip(c, live); else if (arcade()) drawArcadeChips(c, live); else drawPaulaChip(c, live); }

void App::drawSidChip(Canvas& c, bool live) {
    const auto& t = theme();
    const auto& g = view.regs[0];
    const int cutoff = (g[21] & 7) | g[22] << 3, resonance = g[23] >> 4;
    const bool lp = g[24] & 16, bp = g[24] & 32, hp = g[24] & 64, routed = g[23] & 15;
    const bool wide = shape == Shape::Wide;
    const Rect all = chipArea, f = wide ? Rect{all.x, all.y, all.w - 588, all.h} : Rect{all.x, all.y, all.w * .56, all.h};
    if (wide && !live) drawSidStereo(c, {f.right() + 6, all.y, 286, all.h});
    const Rect m{wide ? f.right() + 298 : f.right() + 6, all.y, all.right() - f.right() - (wide ? 298 : 6), all.h};
    const Rect curve{f.x + 10, f.y + 22, wide ? f.w - 250 : f.w - 88, f.h - 30};
    const auto model = [this](int i) { settings.sid = player::SidModel(i); changed(); };
    if (!live) {
        panel(c, f, "FILTER", yellow);
        panel(c, m, "CHIP", blue);
        c.round(curve, 3, t.pit);
        for (int i = 1; i < 4; ++i) c.line(curve.x + curve.w * i / 4, curve.y + 3, curve.x + curve.w * i / 4, curve.bottom() - 3, 0x2c2721);
        const Rect s = wide ? Rect{m.x + 144, m.y + 24, m.w - 154, 22} : Rect{m.x + 8, m.bottom() - 30, m.w - 16, 22};
        segments(c, s, {"AUTO", "6581", "8580"}, int(settings.sid), blue, model);
        if (!wide) return;
        const Rect chip{m.x + 12, m.y + 30, 120, 50};
        for (int i = 0; i < 14; ++i) {
            const double x = chip.x + 5 + (chip.w - 14) * i / 13;
            c.gradient({x, chip.y, 4, 6}, 0xd8d8d0, 0x84847c);
            c.gradient({x, chip.bottom() - 6, 4, 6}, 0x84847c, 0xd8d8d0);
        }
        const Rect body{chip.x, chip.y + 5, chip.w, chip.h - 10};
        c.gradient(body, 0x3c3c3e, 0x1e1e20, 2);
        c.circle(body.x + 2, body.y + body.h / 2, 4, 0x151517);
        char text[64];
        std::snprintf(text, sizeof text, "%s, player at %.0f Hz", shown && shown->sid.info.ntsc ? "NTSC" : "PAL", shown ? shown->rate : 50.);
        c.text({m.x + 144, m.y + 54, m.w - 154, 14}, text, 11, t.muted);
        c.text({m.x + 12, m.y + 94, 60, 14}, "OUTPUT", 10.5, t.muted, Font::Bold);
        return;
    }
    // Typical cutoff laws: the 8580 is close to linear, the 6581 stays low and then climbs steeply.
    const double reg = cutoff / 2047., hz = std::clamp(view.is8580 ? 30 + 12000 * reg : 220 + 17000 / (1 + std::exp(-9 * (reg - .62))), 30., 20000.);
    const double q = view.is8580 ? .707 * std::exp2(resonance / 15. * 2.6) : .707 + resonance / 15. * 1.1;
    const bool on = routed && (lp || bp || hp);
    if (lp || bp || hp) {
        std::vector<Point> points;
        for (int i = 0; i <= 80; ++i) {
            const double w = 20 * std::pow(1000., i / 80.) / hz, re = 1 - w * w, im = w / q, d = re * re + im * im;
            const double nr = (lp ? 1 : 0) - (hp ? w * w : 0), ni = bp ? w : 0, db = 10 * std::log10(std::max(1e-7, (nr * nr + ni * ni) / std::max(1e-9, d)));
            points.push_back({curve.x + 3 + (curve.w - 6) * i / 80, curve.y + std::clamp(curve.h * .4 - db * curve.h / 60, 3., curve.h - 3)});
        }
        auto area = points;
        area.push_back({curve.right() - 3, curve.bottom() - 3});
        area.push_back({curve.x + 3, curve.bottom() - 3});
        c.polygon(area, Color(yellow, on ? .18f : .07f));
        c.polyline(points, on ? yellow : 0x7d8058, 1.8);
    }
    if (!wide) {
        const char* const names[] = {"LP", "BP", "HP"};
        for (int i = 0; i < 3; ++i) lamp(c, {curve.right() + 8, f.y + 8 + i * 24., 28, 20}, names[i], i == 0 ? lp : i == 1 ? bp : hp, yellow);
        knob(c, curve.right() + 58, f.y + 38, 11, reg, 0, yellow, "", std::to_string(cutoff));
        c.text({m.x + 48, m.y + 4, m.w - 56, 14}, view.is8580 ? "8580" : "6581", 11, t.cream, Font::Mono, Align::Right);
        for (int i = 0; i < 2; ++i) bar(c, {m.x + 10, m.y + 24 + i * 10., m.w - 20, 6}, (20 * std::log10(std::max(1e-4, double(view.peak[i]))) + 48) / 48, t.groove, green);
        return;
    }
    const std::pair<const char*, bool> modes[] = {{"LP", lp}, {"BP", bp}, {"HP", hp}, {"3 OFF", (g[24] & 128) != 0}, {"EXT", (g[23] & 8) != 0}};
    for (int i = 0; i < 5; ++i) lamp(c, {f.right() - 230, f.y + 20 + i * 24.5, 48, 21}, modes[i].first, modes[i].second, yellow);
    knob(c, f.right() - 143, f.y + 82, 22, reg, 0, yellow, "CUTOFF", std::to_string(cutoff));
    knob(c, f.right() - 81, f.y + 82, 15, resonance / 15., 0, yellow, "RES", std::to_string(resonance));
    knob(c, f.right() - 30, f.y + 82, 15, (g[24] & 15) / 15., 0, orange, "VOLUME", std::to_string(g[24] & 15));
    c.text({m.x + 22, m.y + 38, 108, 13}, view.is8580 ? "CSG 8580R5" : "MOS 6581", 12, 0xd0d0c8, Font::Mono);
    c.text({m.x + 22, m.y + 51, 108, 12}, view.is8580 ? "1988  HMOS-II" : "1984  NMOS", 9.5, 0x909088, Font::Mono);
    for (int i = 0; i < 2; ++i) bar(c, {m.x + 12, m.y + 114 + i * 13., m.w - 24, 8}, (20 * std::log10(std::max(1e-4, double(view.peak[i]))) + 48) / 48, t.groove, green);
}

void App::drawSidStereo(Canvas& c, Rect s) {
    auto& d = settings.dual;
    panel(c, s, "STEREO", pink);
    if (ownStereo()) { c.text({s.x + 10, s.y + 50, s.w - 20, 40}, "This tune is in stereo already", 12, theme().muted, Font::Regular, Align::Center); return; }
    button(c, {s.right() - 94, s.y + 7, 84, 20}, "DUAL SID", [this] { settings.dual.on = !settings.dual.on; changed(); }, d.on, pink);
    const double y = s.y + 86, step = (s.w - 20) / 4, x = s.x + 10 + step / 2;
    const auto number = [](double v) { return std::to_string(int(std::lround(v))); };
    dial(c, x, y, 18, d.detune, 0, 100, pink, "DETUNE", number(d.detune) + " ct", !d.on);
    dial(c, x + step, y, 18, d.pulse, 0, 2000, pink, "PULSE", number(d.pulse), !d.on);
    dial(c, x + 2 * step, y, 18, d.cutoff, 0, 1000, pink, "CUTOFF", number(d.cutoff), !d.on);
    dial(c, x + 3 * step, y, 18, d.width, 0, 1, pink, "WIDTH", number(d.width * 100) + "%", !d.on);
}

void App::drawStereoStrip(Canvas& c) {
    const Rect s = stereoStrip;
    panel(c, s);
    if (ownStereo()) { c.text(s, "This tune is in stereo already", 11.5, theme().muted, Font::Regular, Align::Center); return; }
    const double y = s.y + 6, h = s.h - 12, more = 56, dual = 76;
    button(c, {s.x + 6, y, dual, h}, "DUAL SID", [this] { settings.dual.on = !settings.dual.on; changed(); }, settings.dual.on, pink);
    button(c, {s.right() - more - 6, y, more, h}, "MORE", [this] { page = Page::Tunes; tab = Tab::Info; stereoPage = fromPlayer = true; listScroll = 0; });
    const double x = s.x + dual + 12, step = (s.right() - more - 12 - x) / sr::voices;
    for (int v = 0; v < sr::voices; ++v) { // big enough for a finger: each press goes on to the next place
        const char* const names[] = {"LEFT", "BOTH", "RIGHT"};
        const int side = int(settings.dual.side[size_t(v)]);
        button(c, {x + v * step, y, step - 6, h}, std::to_string(v + 1) + " " + names[side], [this, v, side] {
            const int next = side == 1 ? 0 : side == 0 ? 2 : 1;
            settings.dual.side[size_t(v)] = player::Side(next);
            if (next != 1) settings.dual.on = true;
            changed();
        }, settings.dual.on && side != 1, theme().voice[v]);
    }
}

void App::drawPaulaChip(Canvas& c, bool live) {
    const auto& t = theme();
    const bool wide = shape == Shape::Wide;
    const Rect all = chipArea;
    const double widthX = wide ? all.x + 474 : all.right() - 34, knobY = all.y + (wide ? 48 : 42);
    const Rect lampAt = wide ? Rect{all.x + 330, all.y + 34, 90, 24} : Rect{all.x + 10, all.bottom() - 28, 96, 20};
    const Rect levels = wide ? Rect{all.x + 540, all.y + 36, 190, 8} : Rect{all.x + 116, all.bottom() - 26, all.w - 190, 6};
    if (!live) {
        panel(c, all, "MACHINE", violet);
        segments(c, wide ? Rect{all.x + 80, all.y + 34, 230, 24} : Rect{all.x + 10, all.y + 24, all.w - 84, 22}, {"A500", "A1200", "DIRECT"}, int(settings.amiga), violet,
                 [this](int i) { settings.amiga = pr::Model(i); changed(); });
        dial(c, widthX, knobY, wide ? 16 : 13, settings.width, 0, 1, violet, "WIDTH", std::to_string(int(std::lround(settings.width * 100))) + "%");
        if (!wide) return;
        c.text({all.x + 10, all.y + 34, 62, 24}, "OUTPUT", 10.5, t.muted, Font::Bold);
        c.text({levels.x, all.y + 16, 80, 14}, "LEVEL", 10.5, t.muted, Font::Bold);
        if (shown) {
            char text[80];
            std::snprintf(text, sizeof text, "%d channels, %d samples", int(shown->channels.size()), int(shown->module.slots.slots.size()));
            c.text({all.x + 756, all.y + 24, all.w - 766, 16}, text, 12, t.cream);
            std::snprintf(text, sizeof text, "%s, player at %.0f Hz", shown->module.recording.ntsc ? "NTSC" : "PAL", shown->rate);
            c.text({all.x + 756, all.y + 44, all.w - 766, 16}, text, 12, t.muted);
        }
        return;
    }
    lamp(c, lampAt, "LED FILTER", view.led, red);
    for (int i = 0; i < 2; ++i) bar(c, {levels.x, levels.y + i * (levels.h + 5), levels.w, levels.h}, (20 * std::log10(std::max(1e-4, double(view.peak[i]))) + 48) / 48, t.groove, green);
}

// --- the notes, moving past a fixed line ---------------------------------------------------------------------

void App::drawRoll(Canvas& c) {
    const auto& t = theme();
    const Rect a = rollArea;
    c.setClip(a);
    c.fill(a, Color(t.pit).mix(0x000000, .1));
    c.frame(a, 0, t.edge);
    if (!shown) {
        c.text(a, player.loading() || server.fetching() ? "LOADING..." : "Choose a tune", 13, t.muted, Font::Regular, Align::Center);
        c.clearClip();
        return;
    }
    const int n = channels();
    const double ruler = 16, now = view.position, span = std::clamp(a.w / 120, 3., 8.);
    const bool together = (a.h - ruler) / n < 13;
    const double header = shape == Shape::Wide ? 92 : 30, x0 = a.x + (together ? 0 : header), w = a.right() - x0, pps = w / span, playX = x0 + .3 * w;
    const auto xOf = [&](double time) { return playX + (time - now) * pps; };
    const double first = now - .3 * span, last = now + .7 * span;

    c.fill({a.x, a.y, a.w, ruler}, Color(t.panelBottom));
    for (int s = std::max(0, int(std::floor(first))); s <= last; ++s) {
        const double x = xOf(s);
        c.line(x, a.y + ruler, x, a.bottom(), Color(t.muted, .13f));
        if (x > x0) { c.line(x, a.y + 10, x, a.y + ruler, t.muted); c.text({x + 4, a.y + 1, 40, 13}, clockText(s), 9.5, t.muted, Font::Bold); }
    }
    float allLow = 127, allHigh = 0;
    for (const auto& ch : shown->channels) if (!ch.notes.empty()) { allLow = std::min(allLow, ch.low); allHigh = std::max(allHigh, ch.high); }

    for (int i = 0; i < n && i < int(shown->channels.size()); ++i) {
        const auto& ch = shown->channels[size_t(i)];
        const Color color = t.voice[i % t.voices];
        const bool silent = player.muted(i);
        const double h = together ? a.h - ruler : (a.h - ruler) / n, y = a.y + ruler + (together ? 0 : i * h);
        std::string sounding;
        if (!together) {
            c.setClip({x0, y, w, h});
            c.fill({x0, y + 1, w, h - 1}, Color(color.rgb, silent ? .03f : .11f));
        }
        const double low = std::max(0.f, together ? allLow : ch.low), high = std::min(130.f, together ? allHigh : ch.high), range = std::max(12., high - low + 2);
        const double top = y + 5, inner = h - 10, thick = std::clamp(inner / range * .9, 2.5, 5.);
        auto it = std::lower_bound(ch.notes.begin(), ch.notes.end(), first - ch.longest, [](const player::Note& note, double at) { return note.start < at; });
        for (; it != ch.notes.end() && it->start <= last; ++it) {
            if (it->end < first) continue;
            const bool on = it->start <= now && now < it->end;
            if (on && !it->noise) sounding = noteName(it->pitch);
            const double at = top + inner * (1 - (std::clamp<double>(it->pitch, low, high) - low + 1) / range);
            const double from = xOf(it->start), to = std::max(from + 1.5, xOf(it->end) - 1);
            const float strength = std::clamp(.35f + .65f * it->level, .35f, 1.f) * (silent ? .25f : it->end < now ? .55f : 1.f);
            const Color ink = on && !silent ? color.mix(0xffffff, .55) : Color(color.rgb, strength);
            const double high2 = on ? thick + 2 : it->noise ? thick * .6 : thick;
            c.fill({from, at - high2 / 2, to - from, high2}, ink);
        }
        if (together) continue;
        c.setClip(a);
        c.fill({a.x, y, header, h}, i % 2 ? Color(t.panelBottom) : Color(t.panelTop));
        c.fill({a.x, y, 4, h}, color);
        c.line(a.x, y, a.right(), y, Color(0x000000, .6f), 1);
        if (header > 50) {
            c.text({a.x + 12, y, 76, h}, arcade() ? arcadeName(i) : "VOICE " + std::to_string(i + 1), 10.5, silent ? Color(t.dim) : color, Font::Bold);
            c.text({a.x + 52, y, header - 58, h}, sounding, 10.5, t.cream, Font::Mono, Align::Right);
        } else c.text({a.x + 6, y, header - 8, h}, std::to_string(i + 1), 11, silent ? Color(t.dim) : color, Font::Bold, Align::Center);
    }
    c.setClip({x0, a.y, w, a.h});
    const double end = xOf(shown->length);
    if (end < a.right()) c.fill({end, a.y, a.right() - end, a.h}, Color(0x000000, .55f));
    c.line(playX, a.y + 6, playX, a.bottom(), t.cream, 1.5);
    c.polygon({{playX - 5, a.y + 2}, {playX + 5, a.y + 2}, {playX, a.y + 10}}, t.cream);
    c.clearClip();
}

// --- buttons at the bottom ----------------------------------------------------------------------------------------

namespace { struct Places { Rect previous, play, next, less, more, song, repeat, time, line, total, volume, extra; }; }
static Places placesIn(Rect p, int shape, bool several, bool extra) { // several: tunes in this song, which take two buttons to repeat
    Places a;
    if (shape == 1) { // a phone upright: the line on top, the buttons below
        const double y = p.y + 38, h = 44, x = p.x + p.w / 2;
        a.time = {p.x + 8, p.y + 6, 40, 24};
        a.total = {p.right() - 48, p.y + 6, 40, 24};
        if (extra) { a.extra = {p.right() - 92, p.y + 5, 86, 28}; a.total.x -= 90; }
        a.line = {p.x + 54, p.y + 8, a.total.x - 6 - p.x - 54, 20};
        a.play = {x - 32, y, 64, h};
        a.previous = {x - 84, y, 46, h};
        a.next = {x + 38, y, 46, h};
        a.less = {p.x + 6, y, 27, h};
        a.song = {p.x + 35, y, x - 88 - p.x - 35 - 29, h};
        a.more = {a.song.right() + 2, y, 27, h};
        a.repeat = {p.right() - 68, y, 60, h};
        if (several) { // one row for all of them
            const double gap = 4, k = (p.w - 12 - 7 * gap) / 334;
            double at = p.x + 6;
            const auto put = [&](Rect& r, double w) { r = {at, y, w * k, h}; at += w * k + gap; };
            put(a.less, 28); put(a.song, 42); put(a.more, 28); put(a.previous, 42); put(a.play, 58); put(a.next, 42);
            a.repeat = {at, y, p.right() - 6 - at, h};
        }
        return a;
    }
    const double h = shape == 0 ? 38 : 34, y = p.y + (p.h - h) / 2;
    a.previous = {p.x + 10, y, 38, h};
    a.play = {p.x + 52, y, 56, h};
    a.next = {p.x + 112, y, 38, h};
    if (extra) a.extra = {p.x + 158, y, 92, h};
    a.time = {p.x + (extra ? 256 : 158), y, 42, h};
    const double right = p.right() - 10;
    a.volume = {right - (shape == 0 ? 110 : 0), y, shape == 0 ? 110. : 0., h};
    const double wide = several ? (shape == 0 ? 104 : 92) : shape == 0 ? 66 : 58;
    a.repeat = {a.volume.x - wide - (shape == 0 ? 12 : 0), y, wide, h};
    a.more = {a.repeat.x - 34, y, 26, h};
    a.song = {a.more.x - 52, y, 52, h};
    a.less = {a.song.x - 26, y, 26, h};
    a.total = {a.less.x - 54, y, 44, h};
    a.line = {a.time.right() + 6, y, a.total.x - a.time.right() - 12, h};
    return a;
}

void App::drawTransport(Canvas& c) {
    const auto& t = theme();
    panel(c, transport);
    const bool several = shown && shown->songs > 1;
    const auto a = placesIn(transport, int(shape), several, !offered.empty());
    const Color ink = t.cream;
    const auto middle = [](Rect r) { return Point{r.x + r.w / 2, r.y + r.h / 2}; };
    button(c, a.previous, "", [this] { step(-1); });
    auto m = middle(a.previous);
    c.fill({m.x - 7, m.y - 7, 2.5, 14}, ink);
    c.polygon({{m.x + 7, m.y - 7}, {m.x + 7, m.y + 7}, {m.x - 4, m.y}}, ink);
    button(c, a.next, "", [this] { step(1); });
    m = middle(a.next);
    c.fill({m.x + 4.5, m.y - 7, 2.5, 14}, ink);
    c.polygon({{m.x - 7, m.y - 7}, {m.x - 7, m.y + 7}, {m.x + 4, m.y}}, ink);
    const bool on = player.playing() || between;
    button(c, a.play, "", [this] { toggle(); }, on, t.voice[1]);
    m = middle(a.play);
    if (on) for (double x : {-7., 2.}) c.fill({m.x + x, m.y - 8, 5, 16}, 0x1a1714);
    else c.polygon({{m.x - 6, m.y - 9}, {m.x - 6, m.y + 9}, {m.x + 9, m.y}}, ink);
    if (!offered.empty()) button(c, a.extra, offered, [this] { if (const auto what = accept) what(); }, true, 0xf0a04b);
    if (!several) button(c, a.repeat, "REPEAT", [this] { repeat = repeat == Repeat::Off ? Repeat::Song : Repeat::Off; }, repeat != Repeat::Off, orange);
    else {
        const double w = (a.repeat.w - 3) / 2;
        for (const auto r : {Repeat::Tune, Repeat::Song}) {
            const bool on = repeat == r;
            const Rect b{a.repeat.x + (r == Repeat::Song ? w + 3 : 0), a.repeat.y, w, a.repeat.h};
            button(c, b, "", [this, r] { repeat = repeat == r ? Repeat::Off : r; }, on, orange);
            const Color text = on ? Color(0x1a1714) : ink;
            const double middle = b.y + b.h / 2;
            c.text({b.x - 4, middle - 14, b.w + 8, 13}, "REPEAT", w < 43 ? 8 : 9, text, Font::Bold, Align::Center);
            c.text({b.x - 4, middle - 1, b.w + 8, 15}, r == Repeat::Tune ? "TUNE" : "SONG", 11, text, Font::Bold, Align::Center);
        }
    }
    if (several) {
        button(c, a.less, "\xe2\x97\x80", [this] { changeSong(-1); });
        button(c, a.more, "\xe2\x96\xb6", [this] { changeSong(1); });
        c.text({a.song.x - 6, a.song.y + a.song.h / 2 - 15, a.song.w + 12, 14}, "TUNE", a.song.w < 45 ? 8.5 : 9.5, t.muted, Font::Bold, Align::Center);
        c.text({a.song.x - 3, a.song.y + a.song.h / 2 - 1, a.song.w + 6, 15}, std::to_string(shown->song) + "/" + std::to_string(shown->songs), a.song.w < 45 && shown->songs > 9 ? 10.5 : 11.5, t.cream, Font::Bold, Align::Center);
    }
    if (a.volume.w > 0) {
        const double y = a.volume.y + a.volume.h / 2;
        const Rect s{a.volume.x, y - 3, a.volume.w, 6};
        c.text({s.x, y - 20, s.w, 13}, "VOLUME", 9.5, t.muted, Font::Bold, Align::Center);
        bar(c, s, settings.volume, t.groove, orange);
        c.gradient({s.x + settings.volume * (s.w - 10), y - 8, 10, 16}, 0xe0d6be, 0x8f8571, 2);
        sliders.push_back({a.volume, [this, s](double x, double) { settings.volume = std::clamp((x - s.x - 5) / (s.w - 10), 0., 1.); player.apply(settings); }});
    }
    c.text(a.total, shown ? clockText(shown->length) : "-:--", 12, t.muted, Font::Mono, Align::Center);
    if (shown) sliders.push_back({a.line, [this, line = a.line](double x, double) { if (shown) target = std::clamp((x - line.x) / line.w, 0., 1.) * shown->length; }, true});
    if (shown && rollArea.w > 0) {
        // Dragging the notes moves the song under the line.
        const auto from = std::make_shared<std::pair<double, double>>(-1, 0);
        const double span = std::clamp(rollArea.w / 120, 3., 8.);
        sliders.push_back({rollArea, [this, from, span](double x, double) {
            if (from->first < 0) *from = {x, player.position()};
            else if (shown && (target >= 0 || std::abs(x - from->first) > 2)) target = std::clamp(from->second - (x - from->first) / rollArea.w * span, 0., double(shown->length));
        }, true});
    }
}

void App::drawTransportLive(Canvas& c) {
    const auto& t = theme();
    const auto a = placesIn(transport, int(shape), shown && shown->songs > 1, !offered.empty());
    c.text(a.time, clockText(view.position), 12, t.cream, Font::Mono, Align::Center);
    const double y = a.line.y + a.line.h / 2;
    const Rect s{a.line.x, y - 4, a.line.w, 8};
    c.round(s, 4, t.groove);
    if ((player.loading() || server.fetching()) && (!shown || time - comingSince > .3)) {
        const double k = std::fmod(time * .7, 1.);
        c.setClip(s);
        c.round({s.x + (s.w * 1.3) * k - s.w * .3, s.y, s.w * .3, s.h}, 4, Color(t.text, .7f));
        c.clearClip();
        return;
    }
    if (!shown || shown->length <= 0) return;
    const double ready = shown->complete ? 1 : std::min(1., std::max(double(shown->recorded) / shown->length, double(player.progress())));
    if (ready < 1) c.round({s.x, s.y, std::max(8., s.w * ready), s.h}, 4, Color(t.muted, .35f));
    const double x = s.w * std::clamp(view.position / shown->length, 0., 1.);
    if (x > 1) c.round({s.x, s.y, std::max(8., x), s.h}, 4, t.voice[1]);
    c.ball(s.x + std::clamp(x, 6., s.w - 6), y, 7, 0xe0d6be, 0x8f8571);
}
}
