#include "ui/canvas.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"

namespace ui {
namespace {
constexpr double pi = 3.14159265358979323846;

struct Glyph { int x = 0, y = 0, w = 0, h = 0; std::vector<uint8_t> cover; };

// Glyph images by font, pixel size and character. Every open editor shares them.
class Fonts {
public:
    static Fonts& get() { static Fonts f; return f; }
    std::mutex lock;

    double advance(Font font, double pixels, int code) const {
        int width = 0, bearing = 0;
        const auto& info = infos[size_t(font)];
        stbtt_GetCodepointHMetrics(&info, code, &width, &bearing);
        return width * stbtt_ScaleForMappingEmToPixels(&info, float(pixels));
    }
    const Glyph& glyph(Font font, double pixels, int code) {
        const int size = int(std::lround(pixels * 4)); // quarter pixels keep the cache small
        auto& slot = cache[{int(font), size, code}];
        if (!slot) {
            slot = std::make_unique<Glyph>();
            const float scale = stbtt_ScaleForMappingEmToPixels(&infos[size_t(font)], float(size) / 4);
            unsigned char* bitmap = stbtt_GetCodepointBitmap(&infos[size_t(font)], scale, scale, code, &slot->w, &slot->h, &slot->x, &slot->y);
            if (bitmap) slot->cover.assign(bitmap, bitmap + slot->w * slot->h);
            stbtt_FreeBitmap(bitmap, nullptr);
        }
        return *slot;
    }

private:
    stbtt_fontinfo infos[3];
    std::map<std::tuple<int, int, int>, std::unique_ptr<Glyph>> cache;
    Fonts() {
        for (int i = 0; i < 3; ++i) stbtt_InitFont(&infos[i], fontData[i], 0);
    }
};

int nextCode(const std::string& s, size_t& i) {
    const auto byte = [&](size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    const unsigned c = byte(i++);
    if (c < 0x80) return int(c);
    const int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (!extra) return '?';
    unsigned code = c & (0x3f >> extra);
    for (int k = 0; k < extra; ++k) {
        if ((byte(i) & 0xc0) != 0x80) return '?';
        code = code << 6 | (byte(i++) & 0x3f);
    }
    return int(code);
}
}

Color Color::mix(Color o, double amount) const {
    uint32_t out = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const double a = rgb >> shift & 255, b = o.rgb >> shift & 255;
        out |= uint32_t(std::lround(a + (b - a) * amount)) << shift;
    }
    return {out, float(alpha + (o.alpha - alpha) * amount)};
}

void Canvas::resize(int pixelWidth, int pixelHeight, double scale) {
    w = std::max(1, pixelWidth);
    h = std::max(1, pixelHeight);
    unit = scale;
    data.assign(size_t(w) * size_t(h), 0);
    clearClip();
}
void Canvas::clearClip() { clipX0 = clipY0 = 0; clipX1 = w; clipY1 = h; }
void Canvas::setClip(Rect r) {
    clipX0 = std::clamp(int(std::floor(r.x * unit)), 0, w);
    clipY0 = std::clamp(int(std::floor(r.y * unit)), 0, h);
    clipX1 = std::clamp(int(std::ceil(r.right() * unit)), clipX0, w);
    clipY1 = std::clamp(int(std::ceil(r.bottom() * unit)), clipY0, h);
}

void Canvas::blend(uint32_t& pixel, uint32_t rgb, float alpha) {
    const int a = int(alpha * 256 + .5f);
    if (a <= 0) return;
    if (a >= 256) { pixel = rgb; return; }
    const uint32_t rb = pixel & 0xff00ff, g = pixel & 0x00ff00;
    const uint32_t srb = rgb & 0xff00ff, sg = rgb & 0x00ff00;
    pixel = (((rb * uint32_t(256 - a) + srb * uint32_t(a)) >> 8) & 0xff00ff) | (((g * uint32_t(256 - a) + sg * uint32_t(a)) >> 8) & 0x00ff00);
}

// --- shapes: signed area coverage, so edges are smooth at any scale ---------------------

bool Canvas::begin(double x0, double y0, double x1, double y1) {
    // Edges left of the clip still count, so only the other three sides may be cut.
    boxX = std::max(clipX0, int(std::floor(x0)));
    boxY = std::max(clipY0, int(std::floor(y0)));
    const int right = std::min(clipX1, int(std::ceil(x1)) + 1), bottom = std::min(clipY1, int(std::ceil(y1)) + 1);
    boxW = right - boxX;
    boxH = bottom - boxY;
    if (boxW <= 0 || boxH <= 0) return false;
    cover.assign(size_t(boxW + 2) * size_t(boxH), 0.f);
    return true;
}

void Canvas::edge(Point a, Point b) {
    if (a.y == b.y) return;
    double direction = 1;
    if (a.y > b.y) { std::swap(a, b); direction = -1; }
    const double slope = (b.x - a.x) / (b.y - a.y);
    const double top = std::max(a.y, double(boxY)), bottom = std::min(b.y, double(boxY + boxH));
    for (int row = int(std::floor(top)); row < bottom; ++row) {
        const double y0 = std::max(top, double(row)), y1 = std::min(bottom, double(row + 1));
        if (y1 <= y0) continue;
        double x0 = a.x + (y0 - a.y) * slope - boxX, x1 = a.x + (y1 - a.y) * slope - boxX;
        double height = (y1 - y0) * direction;
        float* line = &cover[size_t(row - boxY) * size_t(boxW + 2)];
        if (x0 > x1) std::swap(x0, x1);
        const double limit = boxW;
        if (x1 <= 0) { line[0] += float(height); continue; }
        if (x0 >= limit) continue;
        if (x0 < 0 || x1 > limit) { // split at the sides of the box
            const double span = x1 - x0;
            if (x0 < 0) { line[0] += float(height * (-x0 / span)); }
            const double cx0 = std::max(x0, 0.), cx1 = std::min(x1, limit);
            height *= (cx1 - cx0) / span;
            x0 = cx0;
            x1 = cx1;
        }
        const int i0 = int(x0), i1 = int(x1);
        if (i0 == i1) {
            const double middle = (x0 + x1) / 2 - i0;
            line[i0] += float(height * (1 - middle));
            line[i0 + 1] += float(height * middle);
        } else {
            const double per = height / (x1 - x0);
            double carried = 0;
            for (int i = i0; i <= i1; ++i) {
                const double l = std::max(x0, double(i)), r = std::min(x1, double(i + 1));
                const double part = per * (r - l), middle = (l + r) / 2 - i;
                line[i] += float(part * (1 - middle) + carried);
                carried = part * middle;
            }
            line[i1 + 1] += float(carried);
        }
    }
}

void Canvas::shape(const std::vector<Point>& points) {
    for (size_t i = 0; i < points.size(); ++i) {
        const auto &a = points[i], &b = points[(i + 1) % points.size()];
        edge({a.x * unit, a.y * unit}, {b.x * unit, b.y * unit});
    }
}

void Canvas::finish(Color top, Color bottom, double y0, double y1) {
    for (int row = 0; row < boxH; ++row) {
        const float* line = &cover[size_t(row) * size_t(boxW + 2)];
        uint32_t* out = &data[size_t(boxY + row) * size_t(w) + size_t(boxX)];
        Color c = top;
        if (top.rgb != bottom.rgb || top.alpha != bottom.alpha)
            c = top.mix(bottom, std::clamp((boxY + row + .5 - y0 * unit) / std::max(1e-6, (y1 - y0) * unit), 0., 1.));
        float sum = 0;
        for (int i = 0; i < boxW; ++i) {
            sum += line[i];
            const float amount = std::min(1.f, std::abs(sum));
            if (amount > .002f) blend(out[i], c.rgb, amount * c.alpha);
        }
    }
}

void Canvas::fill(Rect r, Color c) {
    if (!begin(r.x * unit, r.y * unit, r.right() * unit, r.bottom() * unit)) return;
    shape({{r.x, r.y}, {r.right(), r.y}, {r.right(), r.bottom()}, {r.x, r.bottom()}});
    finish(c, c, 0, 1);
}

std::vector<Point> Canvas::outline(Rect r, double radius) const {
    radius = std::clamp(radius, 0., std::min(r.w, r.h) / 2);
    if (radius <= 0) return {{r.x, r.y}, {r.right(), r.y}, {r.right(), r.bottom()}, {r.x, r.bottom()}};
    const int steps = std::clamp(int(std::sqrt(radius * unit) * 2.5), 3, 32);
    std::vector<Point> points;
    const Point centers[] = {{r.right() - radius, r.y + radius}, {r.right() - radius, r.bottom() - radius}, {r.x + radius, r.bottom() - radius}, {r.x + radius, r.y + radius}};
    for (int corner = 0; corner < 4; ++corner) {
        for (int i = 0; i <= steps; ++i) {
            const double a = (corner - 1 + double(i) / steps) * pi / 2;
            points.push_back({centers[corner].x + radius * std::cos(a), centers[corner].y + radius * std::sin(a)});
        }
    }
    return points;
}

void Canvas::gradient(Rect r, Color top, Color bottom, double radius) {
    if (r.w <= 0 || r.h <= 0 || !begin(r.x * unit, r.y * unit, r.right() * unit, r.bottom() * unit)) return;
    shape(outline(r, radius));
    finish(top, bottom, r.y, r.bottom());
}
void Canvas::round(Rect r, double radius, Color c) { gradient(r, c, c, radius); }
void Canvas::frame(Rect r, double radius, Color c, double thickness) {
    if (!begin(r.x * unit, r.y * unit, r.right() * unit, r.bottom() * unit)) return;
    shape(outline(r, radius));
    auto inner = outline(r.inset(thickness), radius - thickness);
    std::reverse(inner.begin(), inner.end());
    shape(inner);
    finish(c, c, 0, 1);
}
void Canvas::ball(double x, double y, double radius, Color top, Color bottom) {
    gradient({x - radius, y - radius, 2 * radius, 2 * radius}, top, bottom, radius);
}
void Canvas::circle(double x, double y, double radius, Color c) { ball(x, y, radius, c, c); }

void Canvas::arc(double x, double y, double radius, double from, double to, Color c, double thickness) {
    if (to <= from) return;
    const double outer = radius + thickness / 2, inner = radius - thickness / 2;
    if (!begin((x - outer) * unit, (y - outer) * unit, (x + outer) * unit, (y + outer) * unit)) return;
    const int steps = std::max(2, int(std::ceil((to - from) * std::sqrt(outer * unit) * 2)));
    std::vector<Point> points;
    for (int i = 0; i <= steps; ++i) { const double a = from + (to - from) * i / steps; points.push_back({x + outer * std::cos(a), y + outer * std::sin(a)}); }
    for (int i = steps; i >= 0; --i) { const double a = from + (to - from) * i / steps; points.push_back({x + inner * std::cos(a), y + inner * std::sin(a)}); }
    shape(points);
    finish(c, c, 0, 1);
}

void Canvas::stroke(Point a, Point b, double thickness) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    if (length < 1e-9) return;
    const double nx = -dy / length * thickness / 2, ny = dx / length * thickness / 2;
    // Always the same winding, so overlapping pieces add up instead of cancelling.
    shape({{a.x + nx, a.y + ny}, {a.x - nx, a.y - ny}, {b.x - nx, b.y - ny}, {b.x + nx, b.y + ny}});
}
void Canvas::line(double x1, double y1, double x2, double y2, Color c, double thickness) {
    const double pad = thickness;
    if (!begin((std::min(x1, x2) - pad) * unit, (std::min(y1, y2) - pad) * unit, (std::max(x1, x2) + pad) * unit, (std::max(y1, y2) + pad) * unit)) return;
    stroke({x1, y1}, {x2, y2}, thickness);
    finish(c, c, 0, 1);
}
void Canvas::polyline(const std::vector<Point>& points, Color c, double thickness) {
    if (points.size() < 2) return;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& p : points) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
    if (!begin((x0 - thickness) * unit, (y0 - thickness) * unit, (x1 + thickness) * unit, (y1 + thickness) * unit)) return;
    for (size_t i = 1; i < points.size(); ++i) stroke(points[i - 1], points[i], thickness);
    finish(c, c, 0, 1);
}
void Canvas::polygon(const std::vector<Point>& points, Color c) {
    if (points.size() < 3) return;
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto& p : points) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
    if (!begin(x0 * unit, y0 * unit, x1 * unit, y1 * unit)) return;
    shape(points);
    finish(c, c, 0, 1);
}

// --- text -------------------------------------------------------------------------------

double Canvas::textWidth(const std::string& s, double size, Font font) {
    auto& fonts = Fonts::get();
    std::lock_guard<std::mutex> guard(fonts.lock);
    double width = 0;
    for (size_t i = 0; i < s.size();) width += fonts.advance(font, size, nextCode(s, i));
    return width;
}

void Canvas::text(Rect r, const std::string& s, double size, Color c, Font font, Align align) {
    auto& fonts = Fonts::get();
    std::string shown = s;
    double width = textWidth(s, size, font);
    if (width > r.w + .5 && s.size() > 1) { // shorten with an ellipsis
        std::vector<size_t> starts;
        for (size_t i = 0; i < s.size();) { starts.push_back(i); nextCode(s, i); }
        while (width > r.w && starts.size() > 1) {
            shown = s.substr(0, starts.back()) + "\xe2\x80\xa6";
            starts.pop_back();
            width = textWidth(shown, size, font);
        }
    }
    double x = align == Align::Left ? r.x : align == Align::Right ? r.right() - width : r.x + (r.w - width) / 2;
    x *= unit;
    const double baseline = std::round((r.y + r.h / 2 + size * .36) * unit);
    std::lock_guard<std::mutex> guard(fonts.lock);
    for (size_t i = 0; i < shown.size();) {
        const int code = nextCode(shown, i);
        const auto& g = fonts.glyph(font, size * unit, code);
        const int left = int(std::lround(x)) + g.x, top = int(baseline) + g.y;
        for (int row = std::max(0, clipY0 - top); row < g.h && top + row < clipY1; ++row) {
            uint32_t* out = &data[size_t(top + row) * size_t(w)];
            for (int col = std::max(0, clipX0 - left); col < g.w && left + col < clipX1; ++col)
                if (const int a = g.cover[size_t(row * g.w + col)]) blend(out[left + col], c.rgb, float(a) / 255 * c.alpha);
        }
        x += fonts.advance(font, size * unit, code);
    }
}
}
