#include "pip/gfx/canvas.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include "pip/gfx/font.h"

namespace pip::gfx {
namespace {

uint8_t fill_byte(Gray color)
{
    const uint8_t v = static_cast<uint8_t>(color);
    return static_cast<uint8_t>(v << 6 | v << 4 | v << 2 | v);
}

// Horizontal extent of a rounded rectangle on row y, tested at pixel centers.
bool round_rect_row(const Rect &r, int radius, int y, int &x0, int &x1)
{
    if (r.empty() || y < r.y || y >= r.bottom()) {
        return false;
    }
    radius = std::clamp(radius, 0, std::min(r.w, r.h) / 2);
    const float fy = y + 0.5F;
    float dy = 0.0F;
    if (fy < r.y + radius) {
        dy = (r.y + radius) - fy;
    } else if (fy > r.bottom() - radius) {
        dy = fy - (r.bottom() - radius);
    }
    const float dx = std::sqrt(std::max(0.0F, static_cast<float>(radius * radius) - dy * dy));
    x0 = static_cast<int>(std::ceil(r.x + radius - dx - 0.5F));
    x1 = static_cast<int>(std::floor(r.right() - radius + dx - 0.5F));
    return x0 <= x1;
}

// Horizontal half-width of an ellipse centered on a pixel, dy rows away.
bool ellipse_row(float rx, float ry, int dy, int &half)
{
    if (rx <= 0.0F || ry <= 0.0F || std::abs(dy) > ry) {
        return false;
    }
    const float t = dy / ry;
    half = static_cast<int>(rx * std::sqrt(std::max(0.0F, 1.0F - t * t)));
    return true;
}

}  // namespace

Rect Rect::intersect(const Rect &other) const
{
    const int x0 = std::max(x, other.x);
    const int y0 = std::max(y, other.y);
    const int x1 = std::min(right(), other.right());
    const int y1 = std::min(bottom(), other.bottom());
    return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

Canvas::Canvas(int width, int height, uint8_t *buffer)
    : width_(width), height_(height), stride_((width + 3) / 4), buffer_(buffer), clip_{0, 0, width, height}
{
}

bool Canvas::set_shape(int width, int height)
{
    if (width <= 0 || height <= 0 || (width % 4) != 0 ||
        static_cast<long>(width) * height != static_cast<long>(width_) * height_ || (width_ % 4) != 0) {
        return false;
    }
    width_ = width;
    height_ = height;
    stride_ = static_cast<size_t>(width / 4);
    clip_ = {0, 0, width, height};
    return true;
}

void Canvas::set_clip(const Rect &clip)
{
    clip_ = clip.intersect({0, 0, width_, height_});
}

void Canvas::clear_clip()
{
    clip_ = {0, 0, width_, height_};
}

void Canvas::clear(Gray color)
{
    if (clip_.x == 0 && clip_.y == 0 && clip_.w == width_ && clip_.h == height_) {
        std::memset(buffer_, fill_byte(color), stride_ * height_);
        return;
    }
    fill_rect(clip_, color);
}

void Canvas::set_pixel(int x, int y, Gray color)
{
    if (!clip_.contains(x, y)) {
        return;
    }
    uint8_t &cell = buffer_[y * stride_ + x / 4];
    const int shift = (3 - (x & 3)) * 2;
    cell = static_cast<uint8_t>((cell & ~(0x3 << shift)) | (static_cast<uint8_t>(color) << shift));
}

Gray Canvas::pixel(int x, int y) const
{
    if (x < 0 || y < 0 || x >= width_ || y >= height_) {
        return Gray::White;
    }
    const int shift = (3 - (x & 3)) * 2;
    return static_cast<Gray>((buffer_[y * stride_ + x / 4] >> shift) & 0x3);
}

void Canvas::rotate_180(const Rect &rect)
{
    const int x0 = std::max(rect.x, 0);
    const int y0 = std::max(rect.y, 0);
    const int x1 = std::min(rect.x + rect.w, width_);
    const int y1 = std::min(rect.y + rect.h, height_);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }
    const auto get = [&](int x, int y) {
        return static_cast<uint8_t>((buffer_[y * stride_ + x / 4] >> ((3 - (x & 3)) * 2)) & 0x3);
    };
    const auto put = [&](int x, int y, uint8_t value) {
        uint8_t &cell = buffer_[y * stride_ + x / 4];
        const int shift = (3 - (x & 3)) * 2;
        cell = static_cast<uint8_t>((cell & ~(0x3 << shift)) | (value << shift));
    };
    // Pixel i (in reading order) trades places with pixel count - 1 - i.
    const int w = x1 - x0;
    const long count = static_cast<long>(w) * (y1 - y0);
    for (long i = 0; i < count / 2; ++i) {
        const int ax = x0 + static_cast<int>(i % w);
        const int ay = y0 + static_cast<int>(i / w);
        const int bx = x1 - 1 - static_cast<int>(i % w);
        const int by = y1 - 1 - static_cast<int>(i / w);
        const uint8_t a = get(ax, ay);
        put(ax, ay, get(bx, by));
        put(bx, by, a);
    }
}

void Canvas::span(int x0, int x1, int y, Gray color)
{
    if (y < clip_.y || y >= clip_.bottom()) {
        return;
    }
    x0 = std::max(x0, clip_.x);
    x1 = std::min(x1, clip_.right() - 1);
    int x = x0;
    for (; x <= x1 && (x & 3) != 0; ++x) {
        set_pixel(x, y, color);
    }
    uint8_t *row = buffer_ + y * stride_;
    const uint8_t whole = fill_byte(color);
    for (; x + 3 <= x1; x += 4) {
        row[x / 4] = whole;
    }
    for (; x <= x1; ++x) {
        set_pixel(x, y, color);
    }
}

void Canvas::draw_quarter_turned(const Canvas &turned, bool clockwise)
{
    if (turned.width() != height_ || turned.height() != width_ || (width_ % 4) != 0) {
        return;
    }
    // Clockwise: (x, y) here shows turned's (height - 1 - y, x); else (y, width - 1 - x).
    const size_t source_stride = turned.stride();
    for (int y = 0; y < height_; ++y) {
        const int tx = clockwise ? height_ - 1 - y : y;
        const uint8_t *column = turned.data() + tx / 4;
        const int shift = 6 - 2 * (tx & 3);
        uint8_t *row = buffer_ + static_cast<size_t>(y) * stride_;
        for (int xb = 0; xb < width_ / 4; ++xb) {
            uint8_t packed = 0;
            for (int k = 0; k < 4; ++k) {
                const int x = xb * 4 + k;
                const int ty = clockwise ? x : width_ - 1 - x;
                const uint8_t value = (column[static_cast<size_t>(ty) * source_stride] >> shift) & 0x3;
                packed = static_cast<uint8_t>(packed | (value << (6 - 2 * k)));
            }
            row[xb] = packed;
        }
    }
}

void Canvas::fill_rect(const Rect &rect, Gray color)
{
    const Rect area = rect.intersect(clip_);
    for (int y = area.y; y < area.bottom(); ++y) {
        span(area.x, area.right() - 1, y, color);
    }
}

void Canvas::stroke_rect(const Rect &rect, int thickness, Gray color)
{
    fill_rect({rect.x, rect.y, rect.w, thickness}, color);
    fill_rect({rect.x, rect.bottom() - thickness, rect.w, thickness}, color);
    fill_rect({rect.x, rect.y + thickness, thickness, rect.h - 2 * thickness}, color);
    fill_rect({rect.right() - thickness, rect.y + thickness, thickness, rect.h - 2 * thickness}, color);
}

void Canvas::fill_round_rect(const Rect &rect, int radius, Gray color)
{
    for (int y = std::max(rect.y, clip_.y); y < std::min(rect.bottom(), clip_.bottom()); ++y) {
        int x0 = 0;
        int x1 = 0;
        if (round_rect_row(rect, radius, y, x0, x1)) {
            span(x0, x1, y, color);
        }
    }
}

void Canvas::stroke_round_rect(const Rect &rect, int radius, int thickness, Gray color)
{
    const Rect inner = rect.inset(thickness);
    const int inner_radius = std::max(0, radius - thickness);
    for (int y = std::max(rect.y, clip_.y); y < std::min(rect.bottom(), clip_.bottom()); ++y) {
        int ox0 = 0;
        int ox1 = 0;
        if (!round_rect_row(rect, radius, y, ox0, ox1)) {
            continue;
        }
        int ix0 = 0;
        int ix1 = 0;
        if (round_rect_row(inner, inner_radius, y, ix0, ix1)) {
            span(ox0, ix0 - 1, y, color);
            span(ix1 + 1, ox1, y, color);
        } else {
            span(ox0, ox1, y, color);
        }
    }
}

void Canvas::fill_circle(int cx, int cy, int radius, Gray color)
{
    fill_ellipse(cx, cy, radius, radius, color);
}

void Canvas::fill_ellipse(int cx, int cy, int rx, int ry, Gray color)
{
    const float frx = rx + 0.5F;
    const float fry = ry + 0.5F;
    for (int dy = -ry; dy <= ry; ++dy) {
        int half = 0;
        if (ellipse_row(frx, fry, dy, half)) {
            span(cx - half, cx + half, cy + dy, color);
        }
    }
}

void Canvas::stroke_ellipse(int cx, int cy, int rx, int ry, int thickness, Gray color)
{
    const float orx = rx + 0.5F;
    const float ory = ry + 0.5F;
    const float irx = rx - thickness + 0.5F;
    const float iry = ry - thickness + 0.5F;
    for (int dy = -ry; dy <= ry; ++dy) {
        int outer = 0;
        if (!ellipse_row(orx, ory, dy, outer)) {
            continue;
        }
        int inner = 0;
        if (ellipse_row(irx, iry, dy, inner)) {
            span(cx - outer, cx - inner - 1, cy + dy, color);
            span(cx + inner + 1, cx + outer, cy + dy, color);
        } else {
            span(cx - outer, cx + outer, cy + dy, color);
        }
    }
}

void Canvas::stamp(int cx, int cy, int thickness, Gray color)
{
    if (thickness <= 1) {
        set_pixel(cx, cy, color);
        return;
    }
    // A disc of diameter `thickness` centered on pixel (cx, cy).
    const float radius = thickness / 2.0F;
    const int reach = static_cast<int>(std::ceil(radius));
    for (int dy = -reach; dy <= reach; ++dy) {
        if (std::abs(static_cast<float>(dy)) > radius) {
            continue;
        }
        const int half = static_cast<int>(std::sqrt(radius * radius - static_cast<float>(dy * dy)));
        span(cx - half, cx + half, cy + dy, color);
    }
}

void Canvas::line(Point a, Point b, int thickness, Gray color)
{
    const int dx = b.x - a.x;
    const int dy = b.y - a.y;
    const int steps = std::max(std::abs(dx), std::abs(dy));
    if (steps == 0) {
        stamp(a.x, a.y, thickness, color);
        return;
    }
    for (int i = 0; i <= steps; ++i) {
        const int x = a.x + static_cast<int>(std::lround(static_cast<float>(dx) * i / steps));
        const int y = a.y + static_cast<int>(std::lround(static_cast<float>(dy) * i / steps));
        stamp(x, y, thickness, color);
    }
}

void Canvas::quad_curve(Point a, Point control, Point b, int thickness, Gray color)
{
    const int length = std::abs(control.x - a.x) + std::abs(control.y - a.y) + std::abs(b.x - control.x) +
                       std::abs(b.y - control.y);
    const int segments = std::max(8, length / 4);
    Point previous = a;
    for (int i = 1; i <= segments; ++i) {
        const float s = static_cast<float>(i) / segments;
        const float u = 1.0F - s;
        const Point next = {
            static_cast<int>(std::lround(u * u * a.x + 2 * u * s * control.x + s * s * b.x)),
            static_cast<int>(std::lround(u * u * a.y + 2 * u * s * control.y + s * s * b.y)),
        };
        line(previous, next, thickness, color);
        previous = next;
    }
}

int Canvas::draw_text(int x, int baseline, const char *utf8, const Font &font, Gray color)
{
    const int start = x;
    const char *cursor = utf8;
    while (*cursor != '\0') {
        const Glyph *glyph = find_glyph(font, next_codepoint(cursor));
        if (glyph == nullptr) {
            continue;
        }
        const uint8_t *bits = font.bitmap + glyph->offset;
        for (int row = 0; row < glyph->height; ++row) {
            for (int col = 0; col < glyph->width; ++col) {
                const int bit = row * glyph->width + col;
                if ((bits[bit / 8] & (0x80 >> (bit % 8))) != 0) {
                    set_pixel(x + glyph->left + col, baseline + glyph->top + row, color);
                }
            }
        }
        x += glyph->advance;
    }
    return x - start;
}

int Canvas::draw_wrapped(int x, int baseline, int max_width, int max_lines, const char *utf8, const Font &font,
                         Gray color)
{
    int lines = 0;
    std::string line;
    std::string word;
    const char *cursor = utf8;
    auto flush_line = [&]() {
        if (lines < max_lines) {
            draw_text(x, baseline + lines * font.line_height, line.c_str(), font, color);
        }
        ++lines;
        line.clear();
    };
    auto place_word = [&]() {
        if (word.empty()) {
            return;
        }
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && text_width(font, candidate.c_str()) > max_width) {
            flush_line();
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    while (true) {
        const char c = *cursor;
        if (c == '\0' || c == ' ' || c == '\n') {
            place_word();
            if (c == '\n') {
                flush_line();
            }
            if (c == '\0') {
                break;
            }
            ++cursor;
            continue;
        }
        word.push_back(c);
        ++cursor;
    }
    if (!line.empty()) {
        flush_line();
    }
    return std::min(lines, max_lines);
}

}  // namespace pip::gfx
