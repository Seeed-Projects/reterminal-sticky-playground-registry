#pragma once

#include <cstddef>
#include <cstdint>

namespace pip::gfx {

inline constexpr int kScreenWidth = 800;
inline constexpr int kScreenHeight = 480;
inline constexpr size_t kGrayFrameBytes = kScreenWidth * kScreenHeight / 4;  // 2 bits per pixel
inline constexpr size_t kMonoFrameBytes = kScreenWidth * kScreenHeight / 8;  // 1 bit per pixel

// Black and White survive a mono refresh; Dark and Light only show on a gray4
// refresh (mono maps Dark to black and Light to white).
enum class Gray : uint8_t { Black = 0, Dark = 1, Light = 2, White = 3 };

struct Point {
    int x = 0;
    int y = 0;
};

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    bool contains(int px, int py) const { return px >= x && py >= y && px < right() && py < bottom(); }
    Rect intersect(const Rect &other) const;
    Rect inset(int amount) const { return {x + amount, y + amount, w - 2 * amount, h - 2 * amount}; }
};

struct Font;

// Drawing surface over a caller-owned 2-bit-per-pixel buffer: 4 pixels per
// byte, leftmost pixel in the top two bits. All drawing is clipped to the
// canvas and to the current clip rectangle.
class Canvas {
public:
    Canvas(int width, int height, uint8_t *buffer);

    // Lays the same buffer out as width x height: a landscape canvas becomes
    // a portrait one (plan §3.16). Only the same number of pixels, with rows
    // in whole bytes; false otherwise. Clears the clip.
    bool set_shape(int width, int height);

    int width() const { return width_; }
    int height() const { return height_; }
    size_t stride() const { return stride_; }
    uint8_t *data() { return buffer_; }
    const uint8_t *data() const { return buffer_; }

    void set_clip(const Rect &clip);
    void clear_clip();

    void clear(Gray color = Gray::White);
    void set_pixel(int x, int y, Gray color);
    Gray pixel(int x, int y) const;  // White outside the canvas
    // Turns what's drawn in `rect` (clipped to the canvas, not to the clip
    // rectangle) upside down, for someone across the table.
    void rotate_180(const Rect &rect);
    // Covers this canvas with `turned`, a canvas as tall as this one is wide
    // and as wide as it is tall, turned a quarter. Clockwise lays turned's top
    // edge along this canvas's left edge: the picture for someone holding the
    // device turned a quarter clockwise.
    void draw_quarter_turned(const Canvas &turned, bool clockwise);

    void fill_rect(const Rect &rect, Gray color);
    void stroke_rect(const Rect &rect, int thickness, Gray color);
    void fill_round_rect(const Rect &rect, int radius, Gray color);
    void stroke_round_rect(const Rect &rect, int radius, int thickness, Gray color);
    void fill_circle(int cx, int cy, int radius, Gray color);
    void fill_ellipse(int cx, int cy, int rx, int ry, Gray color);
    void stroke_ellipse(int cx, int cy, int rx, int ry, int thickness, Gray color);
    void line(Point a, Point b, int thickness, Gray color);  // round caps
    void quad_curve(Point a, Point control, Point b, int thickness, Gray color);

    // Draws UTF-8 text with its baseline at y. Returns the advance in pixels.
    int draw_text(int x, int baseline, const char *utf8, const Font &font, Gray color);

    // Wraps at spaces to fit max_width; draws at most max_lines lines starting
    // with the first baseline at y. Returns the number of lines drawn.
    int draw_wrapped(int x, int baseline, int max_width, int max_lines, const char *utf8, const Font &font,
                     Gray color);

private:
    void span(int x0, int x1, int y, Gray color);  // inclusive x range, clipped
    void stamp(int cx, int cy, int thickness, Gray color);

    int width_;
    int height_;
    size_t stride_;
    uint8_t *buffer_;
    Rect clip_;
};

}  // namespace pip::gfx
