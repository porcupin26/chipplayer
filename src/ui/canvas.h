// A small software painter. Both platforms draw the panel with it and only copy the finished pixels to
// the window, so the editor looks the same everywhere and needs no graphics library.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ui {

extern const unsigned char* const fontData[3];
enum class Font { Regular, Bold, Mono };
enum class Align { Left, Center, Right };

struct Color {
    uint32_t rgb = 0;
    float alpha = 1;
    constexpr Color(uint32_t rgb, float alpha = 1) : rgb(rgb), alpha(alpha) {}
    Color mix(Color other, double amount) const;
};

struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
    bool contains(double px, double py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect inset(double d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    double right() const { return x + w; }
    double bottom() const { return y + h; }
};

struct Point { double x, y; };

class Canvas {
public:
    // Drawing uses logical units; the pixel size is the logical size times the scale.
    void resize(int pixelWidth, int pixelHeight, double scale);
    int width() const { return w; }
    int height() const { return h; }
    double scale() const { return unit; }
    const uint32_t* pixels() const { return data.data(); } // 0x00RRGGBB
    uint32_t* pixels() { return data.data(); }

    void setClip(Rect);
    void clearClip();

    void fill(Rect, Color);
    void gradient(Rect, Color top, Color bottom, double radius = 0);
    void round(Rect, double radius, Color);
    void frame(Rect, double radius, Color, double thickness = 1);
    void circle(double x, double y, double radius, Color);
    void ball(double x, double y, double radius, Color top, Color bottom); // shaded from top to bottom
    void arc(double x, double y, double radius, double from, double to, Color, double thickness); // radians, clockwise from the right
    void line(double x1, double y1, double x2, double y2, Color, double thickness = 1);
    void polyline(const std::vector<Point>&, Color, double thickness = 1);
    void polygon(const std::vector<Point>&, Color);

    void text(Rect, const std::string& utf8, double size, Color, Font = Font::Regular, Align = Align::Left);
    static double textWidth(const std::string& utf8, double size, Font);

private:
    int w = 0, h = 0;
    double unit = 1;
    std::vector<uint32_t> data;
    int clipX0 = 0, clipY0 = 0, clipX1 = 0, clipY1 = 0;

    // Coverage is accumulated here, one cell per pixel of the shape's bounding box.
    std::vector<float> cover;
    int boxX = 0, boxY = 0, boxW = 0, boxH = 0;
    bool begin(double x0, double y0, double x1, double y1); // pixels
    void edge(Point a, Point b);
    void shape(const std::vector<Point>&);                  // logical units
    void stroke(Point a, Point b, double thickness);
    void finish(Color top, Color bottom, double y0, double y1);
    void blend(uint32_t& pixel, uint32_t rgb, float alpha);
    std::vector<Point> outline(Rect, double radius) const;
};
}
