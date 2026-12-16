#include "pip/ui/pip_art.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

#include "pip/gfx/fonts.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Point;
using gfx::Rect;

constexpr int kOutline = 6;
constexpr int kEyeDx = 34;
constexpr int kEyeDy = -6;

void draw_open_eye(Canvas &canvas, int x, int y, int radius)
{
    canvas.fill_circle(x, y, radius, Gray::Black);
    canvas.fill_circle(x + radius / 3, y - radius / 3, radius / 3, Gray::White);
}

void draw_eyes(Canvas &canvas, int cx, int cy, Expression expression)
{
    const int lx = cx - kEyeDx;
    const int rx = cx + kEyeDx;
    const int y = cy + kEyeDy;
    switch (expression) {
    case Expression::Neutral:
        draw_open_eye(canvas, lx, y, 10);
        draw_open_eye(canvas, rx, y, 10);
        break;
    case Expression::Curious:
        draw_open_eye(canvas, lx, y, 9);
        draw_open_eye(canvas, rx, y - 2, 13);
        break;
    case Expression::Happy:  // closed, upturned
    case Expression::Proud:
        for (int x : {lx, rx}) {
            canvas.quad_curve({x - 12, y + 4}, {x, y - 12}, {x + 12, y + 4}, 5, Gray::Black);
        }
        break;
    case Expression::Focused:  // open, with heavy lids
        for (int x : {lx, rx}) {
            canvas.fill_circle(x, y, 10, Gray::Black);
            canvas.fill_rect({x - 11, y - 11, 23, 8}, Gray::White);
            canvas.line({x - 13, y - 3}, {x + 13, y - 3}, 4, Gray::Black);
        }
        break;
    case Expression::Blink:
        for (int x : {lx, rx}) {
            canvas.quad_curve({x - 12, y}, {x, y + 6}, {x + 12, y}, 4, Gray::Black);
        }
        break;
    case Expression::Sleepy:
        for (int x : {lx, rx}) {
            canvas.quad_curve({x - 12, y + 2}, {x, y + 10}, {x + 12, y + 2}, 4, Gray::Black);
        }
        break;
    }
}

void draw_mouth(Canvas &canvas, int cx, int cy, Expression expression)
{
    const int y = cy + 18;
    switch (expression) {
    case Expression::Neutral:
    case Expression::Blink:  // small "w" mouth
        canvas.quad_curve({cx - 14, y}, {cx - 7, y + 12}, {cx, y}, 4, Gray::Black);
        canvas.quad_curve({cx, y}, {cx + 7, y + 12}, {cx + 14, y}, 4, Gray::Black);
        break;
    case Expression::Happy:
        canvas.quad_curve({cx - 20, y - 2}, {cx, y + 22}, {cx + 20, y - 2}, 5, Gray::Black);
        break;
    case Expression::Curious:
        canvas.stroke_ellipse(cx, y + 4, 7, 8, 4, Gray::Black);
        break;
    case Expression::Sleepy:
        canvas.line({cx - 8, y + 4}, {cx + 8, y + 4}, 4, Gray::Black);
        break;
    case Expression::Focused:
        canvas.line({cx - 9, y + 4}, {cx + 9, y + 4}, 4, Gray::Black);
        break;
    case Expression::Proud:  // wide open grin
        canvas.fill_ellipse(cx, y, 18, 14, Gray::Black);
        canvas.fill_rect({cx - 19, y - 15, 39, 15}, Gray::White);
        break;
    }
}

void draw_sparkle(Canvas &canvas, int x, int y, int size)
{
    canvas.line({x - size, y}, {x + size, y}, 3, Gray::Black);
    canvas.line({x, y - size}, {x, y + size}, 3, Gray::Black);
}

void draw_cheeks(Canvas &canvas, int cx, int cy)
{
    for (int side : {-1, 1}) {
        const int base = cx + side * 62;
        for (int i = 0; i < 2; ++i) {
            const int x = base + i * 8 - 4;
            canvas.line({x - 2, cy + 20}, {x + 2, cy + 10}, 3, Gray::Black);
        }
    }
}

// A four-pointed twinkle: two thin crossed ellipses, so the arms taper.
void draw_twinkle(Canvas &canvas, int x, int y, int size)
{
    const int waist = std::max(2, size / 4);
    canvas.fill_ellipse(x, y, size, waist, Gray::Black);
    canvas.fill_ellipse(x, y, waist, size, Gray::Black);
}

// A "Z" of strokes, `size` px tall.
void draw_z(Canvas &canvas, int x, int y, int size, int thickness)
{
    const int w = size * 4 / 5;
    canvas.line({x, y}, {x + w, y}, thickness, Gray::Black);
    canvas.line({x + w, y}, {x, y + size}, thickness, Gray::Black);
    canvas.line({x, y + size}, {x + w, y + size}, thickness, Gray::Black);
}

// A sleepy crescent moon, opening to the right: a disc of radius r with a
// second disc cut from it, outlined in black and filled light gray, with a
// closed eye and a blush.
void draw_moon(Canvas &canvas, int x, int y, int r)
{
    constexpr int kLine = 4;
    const int cut_x = x + r * 3 / 5;
    const int cut_y = y - r / 4;
    const int cut_r = r * 4 / 5;
    for (int py = y - r - 1; py <= y + r + 1; ++py) {
        for (int px = x - r - 1; px <= x + r + 1; ++px) {
            const double outer = std::hypot(px - x, py - y);
            const double cut = std::hypot(px - cut_x, py - cut_y);
            if (outer > r || cut <= cut_r) {
                continue;
            }
            const bool edge = outer > r - kLine || cut < cut_r + kLine;
            canvas.set_pixel(px, py, edge ? Gray::Black : Gray::Light);
        }
    }
    // A closed eye on the moon's broad side, and a blush under it.
    const int ex = x - r / 2;
    const int ey = y + r / 6;
    canvas.quad_curve({ex - 8, ey - 2}, {ex, ey + 6}, {ex + 8, ey - 2}, 3, Gray::Black);
    canvas.fill_ellipse(ex - 2, ey + 13, 6, 4, Gray::Dark);
}

// A rounded shape with a black outline: the shape in black, then again
// `line` px inside in its fill.
void outlined_round_rect(Canvas &canvas, const Rect &rect, int radius, Gray fill, int line)
{
    canvas.fill_round_rect(rect, radius, Gray::Black);
    canvas.fill_round_rect(rect.inset(line), std::max(radius - line, 1), fill);
}

// A short dashed line, for stitching.
void draw_stitches(Canvas &canvas, Point from, Point to, Gray color)
{
    const int dx = to.x - from.x;
    const int dy = to.y - from.y;
    const int steps = std::max(std::abs(dx), std::abs(dy)) / 12;
    for (int i = 0; i < steps; ++i) {
        const Point a = {from.x + dx * (2 * i) / (2 * steps), from.y + dy * (2 * i) / (2 * steps)};
        const Point b = {from.x + dx * (2 * i + 1) / (2 * steps), from.y + dy * (2 * i + 1) / (2 * steps)};
        canvas.line(a, b, 2, color);
    }
}


// --- Holiday outfits (plan §3.11) ---------------------------------------------
// Drawn in code like the rest of Pip, over the same head: its top edge is at
// cy - 84 and its antennae rise from cx +-40 to tips at cx +-74, cy - 134.
// Hats sit between the antennae. `gray` softens fills for the sleep screen;
// otherwise everything is black and white for mono refreshes.

void fill_triangle(Canvas &canvas, Point a, Point b, Point c, Gray color)
{
    const int top = std::min({a.y, b.y, c.y});
    const int bottom = std::max({a.y, b.y, c.y});
    const Point edges[3][2] = {{a, b}, {b, c}, {c, a}};
    for (int y = top; y <= bottom; ++y) {
        int left = 1 << 20;
        int right = -(1 << 20);
        for (const auto &edge : edges) {
            const Point p = edge[0];
            const Point q = edge[1];
            if ((y < p.y && y < q.y) || (y > p.y && y > q.y) || p.y == q.y) {
                if (p.y == q.y && y == p.y) {
                    left = std::min({left, p.x, q.x});
                    right = std::max({right, p.x, q.x});
                }
                continue;
            }
            const int x = p.x + (q.x - p.x) * (y - p.y) / (q.y - p.y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
        if (left <= right) {
            canvas.fill_rect({left, y, right - left + 1, 1}, color);
        }
    }
}

void outline_triangle(Canvas &canvas, Point a, Point b, Point c, int line, Gray color)
{
    canvas.line(a, b, line, color);
    canvas.line(b, c, line, color);
    canvas.line(c, a, line, color);
}

// A heart, `size` px across, pointing down, centered on (x, y).
void draw_heart(Canvas &canvas, int x, int y, int size, Gray color)
{
    const int r = std::max(2, size / 4);
    canvas.fill_circle(x - r, y - r / 2, r + 1, color);
    canvas.fill_circle(x + r, y - r / 2, r + 1, color);
    fill_triangle(canvas, {x - 2 * r - 1, y - r / 4}, {x + 2 * r + 1, y - r / 4}, {x, y + 2 * r + 1}, color);
}

// A snowflake or a small star: three crossing strokes.
void draw_flake(Canvas &canvas, int x, int y, int size, int line, Gray color = Gray::Black)
{
    canvas.line({x - size, y}, {x + size, y}, line, color);
    canvas.line({x - size / 2, y - size * 7 / 8}, {x + size / 2, y + size * 7 / 8}, line, color);
    canvas.line({x - size / 2, y + size * 7 / 8}, {x + size / 2, y - size * 7 / 8}, line, color);
}

// A shamrock: three leaves on a stem.
void draw_shamrock(Canvas &canvas, int x, int y, int size, Gray color)
{
    const int r = std::max(3, size / 4);
    canvas.fill_circle(x, y - r, r, color);
    canvas.fill_circle(x - r, y + r / 3, r, color);
    canvas.fill_circle(x + r, y + r / 3, r, color);
    canvas.quad_curve({x, y + r / 2}, {x + r / 2, y + 2 * r}, {x + r, y + 3 * r}, 3, color);
}

// A leaf falling: two arcs meeting at the ends, and a vein.
void draw_leaf(Canvas &canvas, int x, int y, int size, int lean)
{
    const Point a = {x - size, y - lean};
    const Point b = {x + size, y + lean};
    canvas.quad_curve(a, {x, y - size}, b, 3, Gray::Black);
    canvas.quad_curve(a, {x, y + size}, b, 3, Gray::Black);
    canvas.line(a, b, 2, Gray::Black);
    canvas.line(b, {b.x + 6, b.y + 4}, 3, Gray::Black);  // the stalk
}

// A top hat on the head, tilted a little: brim, crown and band. The crown's
// fill and the band's are given (white and black for 1-bit).
void draw_top_hat(Canvas &canvas, int cx, int cy, int height, Gray crown, Gray band, int line)
{
    const int base = cy - 80;
    const int top = base - height;
    // The crown narrows a little toward the top.
    fill_triangle(canvas, {cx - 37, base}, {cx + 39, base - 2}, {cx + 34, top}, crown);
    fill_triangle(canvas, {cx - 37, base}, {cx + 34, top}, {cx - 30, top + 2}, crown);
    canvas.line({cx - 37, base}, {cx - 30, top + 2}, line, Gray::Black);
    canvas.line({cx + 39, base - 2}, {cx + 34, top}, line, Gray::Black);
    canvas.line({cx - 30, top + 2}, {cx + 34, top}, line, Gray::Black);
    // The band just above the brim.
    fill_triangle(canvas, {cx - 36, base - 5}, {cx + 38, base - 7}, {cx + 38, base - 21}, band);
    fill_triangle(canvas, {cx - 36, base - 5}, {cx + 38, base - 21}, {cx - 35, base - 19}, band);
    // The brim.
    canvas.fill_ellipse(cx + 1, base, 56, 9, Gray::White);
    canvas.stroke_ellipse(cx + 1, base, 56, 9, line, Gray::Black);
}

// What goes behind the head (bunny ears), drawn before Pip's body.
void draw_outfit_behind(Canvas &canvas, int cx, int cy, Outfit outfit, bool gray)
{
    if (outfit != Outfit::BunnyEars) {
        return;
    }
    for (int side : {-1, 1}) {
        const int ex = cx + side * 34;
        canvas.fill_ellipse(ex, cy - 108, 21, 50, Gray::White);
        canvas.stroke_ellipse(ex, cy - 108, 21, 50, kOutline, Gray::Black);
        if (gray) {
            canvas.fill_ellipse(ex, cy - 104, 9, 32, Gray::Light);
        } else {
            canvas.stroke_ellipse(ex, cy - 104, 8, 30, 3, Gray::Black);
        }
    }
}

// What goes on the head and around the body, drawn after Pip's face.
void draw_outfit_front(Canvas &canvas, int cx, int cy, Outfit outfit, bool gray)
{
    const Gray soft = gray ? Gray::Light : Gray::White;
    const Gray deep = gray ? Gray::Dark : Gray::Black;
    switch (outfit) {
    case Outfit::PartyHat: {
        // A striped cone, leaning right, with a pom-pom.
        const Point left = {cx - 40, cy - 78};
        const Point right = {cx + 36, cy - 88};
        const Point tip = {cx + 18, cy - 152};
        fill_triangle(canvas, left, right, tip, soft);
        for (int i = 1; i <= 3; ++i) {
            // Bands across the cone, from one side to the other.
            const Point a = {left.x + (tip.x - left.x) * i / 4, left.y + (tip.y - left.y) * i / 4};
            const Point b = {right.x + (tip.x - right.x) * i / 4, right.y + (tip.y - right.y) * i / 4};
            canvas.line(a, b, 7 - i, deep);
        }
        outline_triangle(canvas, left, right, tip, 5, Gray::Black);
        canvas.fill_circle(tip.x, tip.y - 4, 10, gray ? Gray::Dark : Gray::Black);
        break;
    }
    case Outfit::Hearts:
        // A heart clip on the head, beside the right antenna, edged in white.
        draw_heart(canvas, cx + 60, cy - 72, 42, Gray::White);
        draw_heart(canvas, cx + 60, cy - 72, 32, Gray::Black);
        if (gray) {
            draw_heart(canvas, cx + 60, cy - 74, 18, Gray::Light);
        }
        break;
    case Outfit::Shamrock:
        draw_top_hat(canvas, cx, cy, 56, soft, Gray::Black, 5);
        draw_shamrock(canvas, cx + 2, cy - 120, 30, Gray::Black);
        break;
    case Outfit::StarHat:
        // A striped top hat with stars on its band.
        draw_top_hat(canvas, cx, cy, 58, Gray::White, Gray::Black, 5);
        for (int i = 0; i < 4; ++i) {
            canvas.fill_rect({cx - 24 + i * 14, cy - 132, 6, 28}, deep);
        }
        for (int i = -1; i <= 1; ++i) {
            canvas.fill_circle(cx + 1 + i * 20, cy - 93, 4, Gray::White);  // stars, as dots on the band
        }
        break;
    case Outfit::WitchHat: {
        // A tall cone with a bent tip, a band and a buckle, on a wide brim.
        const Gray hat = gray ? Gray::Dark : Gray::Black;
        const Point left = {cx - 44, cy - 84};
        const Point right = {cx + 44, cy - 86};
        const Point bend = {cx + 6, cy - 142};
        fill_triangle(canvas, left, right, bend, hat);
        // The tip flops over to one side, narrowing as it goes.
        canvas.line({cx + 2, cy - 134}, {cx + 26, cy - 150}, 14, hat);
        canvas.line({cx + 26, cy - 150}, {cx + 48, cy - 152}, 8, hat);
        // The band just above the brim, as wide as the cone where it sits.
        const Gray band = gray ? Gray::Light : Gray::White;
        fill_triangle(canvas, {cx - 35, cy - 95}, {cx + 38, cy - 95}, {cx + 32, cy - 107}, band);
        fill_triangle(canvas, {cx - 35, cy - 95}, {cx + 32, cy - 107}, {cx - 25, cy - 107}, band);
        canvas.stroke_rect({cx - 5, cy - 109, 15, 15}, 3, Gray::Black);
        canvas.fill_ellipse(cx, cy - 82, 70, 12, hat);
        break;
    }
    case Outfit::PilgrimHat:
        // A plain tall hat with a buckle on its band.
        draw_top_hat(canvas, cx, cy, 56, gray ? Gray::Dark : Gray::Black, Gray::White, 5);
        canvas.stroke_rect({cx - 9, cy - 102, 20, 18}, 3, Gray::Black);
        break;
    case Outfit::Scarf: {
        if (gray) {
            // Asleep the quilt hides a scarf: a knitted beanie with a pom-pom instead.
            canvas.fill_ellipse(cx, cy - 84, 58, 40, Gray::Light);
            canvas.fill_rect({cx - 62, cy - 84, 124, 44}, Gray::White);  // only the dome above the head shows
            canvas.stroke_ellipse(cx, cy - 84, 58, 40, 5, Gray::Black);
            canvas.fill_rect({cx - 64, cy - 84, 128, 46}, Gray::White);  // all of its lower stroke, too
            canvas.stroke_round_rect({cx - 104, cy - 84, 208, 168}, 74, kOutline, Gray::Black);  // the head again
            for (int x = cx - 40; x <= cx + 40; x += 20) {
                canvas.line({x, cy - 118 + std::abs(x - cx) / 3}, {x, cy - 92}, 4, Gray::Dark);
            }
            const Rect cuff = {cx - 62, cy - 98, 124, 22};
            canvas.fill_round_rect(cuff, 10, Gray::Dark);
            canvas.stroke_round_rect(cuff, 10, 4, Gray::Black);
            canvas.fill_circle(cx, cy - 128, 13, Gray::White);
            canvas.stroke_ellipse(cx, cy - 128, 13, 13, 4, Gray::Black);
            break;
        }
        // Wrapped round the middle, with a tail and its fringe.
        const Rect wrap = {cx - 100, cy + 36, 200, 22};
        canvas.fill_round_rect(wrap, 10, soft);
        canvas.stroke_round_rect(wrap, 10, 4, Gray::Black);
        for (int x = wrap.x + 18; x < wrap.x + wrap.w - 12; x += 22) {
            canvas.fill_rect({x, wrap.y + 4, 6, wrap.h - 8}, deep);
        }
        const Rect tail = {cx + 40, cy + 50, 28, 48};
        canvas.fill_round_rect(tail, 6, soft);
        canvas.stroke_round_rect(tail, 6, 4, Gray::Black);
        for (int y = tail.y + 12; y < tail.y + tail.h - 6; y += 14) {
            canvas.fill_rect({tail.x + 4, y, tail.w - 8, 5}, deep);
        }
        for (int i = 0; i < 4; ++i) {
            canvas.line({tail.x + 5 + i * 6, tail.y + tail.h}, {tail.x + 5 + i * 6, tail.y + tail.h + 9}, 2,
                        Gray::Black);
        }
        break;
    }
    case Outfit::BunnyEars:
    case Outfit::None:
        break;
    }
}


// --- Holiday scenes on the Companion page (more pizazz, 2026-11-20) ----------
// Black and white. A garland across the top of the page in swags (none over
// Pip's head), a piece in each bottom corner by Pip's feet, and a few
// sprinkles beside Pip. Corner pieces are drawn on their base line, centered
// on x, within 34 px either side.

constexpr double kPi = 3.14159265358979;

// A point along a quadratic curve, t from 0 to 1.
Point on_curve(Point a, Point control, Point b, double t)
{
    const double u = 1 - t;
    return {static_cast<int>(std::lround(u * u * a.x + 2 * u * t * control.x + t * t * b.x)),
            static_cast<int>(std::lround(u * u * a.y + 2 * u * t * control.y + t * t * b.y))};
}

// A five-pointed star of outer radius r, point up.
void draw_star(Canvas &canvas, int x, int y, int r, Gray color)
{
    Point outer[5];
    Point inner[5];
    for (int i = 0; i < 5; ++i) {
        const double a = -kPi / 2 + i * 2 * kPi / 5;
        const double b = a + kPi / 5;
        outer[i] = {x + static_cast<int>(std::lround(r * std::cos(a))), y + static_cast<int>(std::lround(r * std::sin(a)))};
        inner[i] = {x + static_cast<int>(std::lround(r * 0.42 * std::cos(b))),
                    y + static_cast<int>(std::lround(r * 0.42 * std::sin(b)))};
    }
    for (int i = 0; i < 5; ++i) {
        fill_triangle(canvas, {x, y}, outer[i], inner[i], color);
        fill_triangle(canvas, {x, y}, inner[i], outer[(i + 1) % 5], color);
    }
}

// A white shape's outline: the black ellipse, then white inside it.
void outlined_ellipse(Canvas &canvas, int x, int y, int rx, int ry, int line)
{
    canvas.fill_ellipse(x, y, rx, ry, Gray::Black);
    canvas.fill_ellipse(x, y, rx - line, ry - line, Gray::White);
}

void outlined_rect(Canvas &canvas, const Rect &rect, int line)
{
    canvas.fill_rect(rect, Gray::White);
    canvas.stroke_rect(rect, line, Gray::Black);
}

// A burst of short rays, for fireworks.
void draw_burst(Canvas &canvas, int x, int y, int inner, int outer, int rays)
{
    for (int i = 0; i < rays; ++i) {
        const double a = i * 2 * kPi / rays;
        canvas.line({x + static_cast<int>(inner * std::cos(a)), y + static_cast<int>(inner * std::sin(a))},
                    {x + static_cast<int>(outer * std::cos(a)), y + static_cast<int>(outer * std::sin(a))}, 3,
                    Gray::Black);
    }
    canvas.fill_circle(x, y, 3, Gray::Black);
}

// A little bat, wings spread, `scale` 2 for the usual size.
void draw_bat(Canvas &canvas, int bx, int by, int scale)
{
    canvas.fill_ellipse(bx, by, 7 * scale / 2, 9 * scale / 2, Gray::Black);
    for (int side : {-1, 1}) {
        const int s = side * scale;
        canvas.quad_curve({bx, by}, {bx + s * 7, by - 8 * scale}, {bx + s * 15, by - 2 * scale}, 2 * scale, Gray::Black);
        canvas.quad_curve({bx + s * 15, by - 2 * scale}, {bx + s * 11, by + scale}, {bx + s * 9, by + 4 * scale}, 3,
                          Gray::Black);
        canvas.quad_curve({bx + s * 9, by + 4 * scale}, {bx + s * 6, by + scale}, {bx + s * 3, by + 3 * scale}, 3,
                          Gray::Black);
    }
}

void draw_balloon(Canvas &canvas, int x, int y, bool dark)
{
    // A string first, wavy, then the balloon and its knot.
    canvas.quad_curve({x, y + 18}, {x - 8, y + 34}, {x + 2, y + 50}, 2, Gray::Black);
    if (dark) {
        canvas.fill_ellipse(x, y, 14, 17, Gray::Black);
        canvas.fill_ellipse(x - 5, y - 7, 3, 5, Gray::White);  // a shine
    } else {
        outlined_ellipse(canvas, x, y, 14, 17, 3);
        canvas.fill_ellipse(x - 5, y - 7, 2, 4, Gray::Black);
    }
    fill_triangle(canvas, {x - 4, y + 21}, {x + 4, y + 21}, {x, y + 15}, Gray::Black);
}

void draw_confetti(Canvas &canvas, std::initializer_list<Point> points)
{
    for (const Point p : points) {
        const int d = (p.x + p.y) % 3 == 0 ? 5 : -5;
        canvas.line({p.x - 5, p.y - d}, {p.x + 5, p.y + d}, 4, Gray::Black);
    }
}

void draw_flower(Canvas &canvas, int x, int y, int r)
{
    for (int i = 0; i < 5; ++i) {
        const double a = -kPi / 2 + i * 2 * kPi / 5;
        const int px = x + static_cast<int>(r * std::cos(a));
        const int py = y + static_cast<int>(r * std::sin(a));
        canvas.fill_circle(px, py, r * 2 / 3 + 2, Gray::Black);
        canvas.fill_circle(px, py, r * 2 / 3 - 1, Gray::White);
    }
    canvas.fill_circle(x, y, r / 2 + 1, Gray::Black);
}

enum class Garland { Pennants, Stars, Hearts, Shamrocks, Eggs, Lights, Leaves };

// One thing hanging from the garland at `at`.
void draw_hanging(Canvas &canvas, Garland kind, Point at, int index)
{
    const bool dark = index % 2 == 0;
    switch (kind) {
    case Garland::Pennants:
    case Garland::Stars:
    case Garland::Shamrocks:
    case Garland::Eggs: {
        const Point l = {at.x - 11, at.y};
        const Point r = {at.x + 11, at.y};
        const Point tip = {at.x, at.y + 24};
        fill_triangle(canvas, l, r, tip, dark ? Gray::Black : Gray::White);
        outline_triangle(canvas, l, r, tip, 3, Gray::Black);
        const Gray mark = dark ? Gray::White : Gray::Black;
        if (kind == Garland::Pennants) {
            canvas.fill_circle(at.x, at.y + 8, 3, mark);
        } else if (kind == Garland::Stars) {
            draw_star(canvas, at.x, at.y + 8, 6, mark);
        } else if (kind == Garland::Shamrocks) {
            draw_shamrock(canvas, at.x - 1, at.y + 6, 12, mark);
        } else {
            for (int i = 0; i < 3; ++i) {  // a painted egg's zigzag
                const int x = at.x - 6 + i * 4;
                canvas.line({x, at.y + 7 + (i % 2) * 4}, {x + 4, at.y + 7 + ((i + 1) % 2) * 4}, 2, mark);
            }
        }
        break;
    }
    case Garland::Hearts:
        canvas.line({at.x, at.y}, {at.x, at.y + 6}, 2, Gray::Black);
        draw_heart(canvas, at.x, at.y + 14, 20, Gray::Black);
        if (!dark) {
            draw_heart(canvas, at.x, at.y + 13, 11, Gray::White);
        }
        break;
    case Garland::Lights:
        canvas.fill_rect({at.x - 3, at.y, 7, 6}, Gray::Black);  // the socket
        if (dark) {
            canvas.fill_ellipse(at.x, at.y + 13, 6, 8, Gray::Black);
        } else {
            // A lit bulb, glowing.
            outlined_ellipse(canvas, at.x, at.y + 13, 6, 8, 2);
            for (int side : {-1, 1}) {
                canvas.line({at.x + side * 10, at.y + 9}, {at.x + side * 15, at.y + 7}, 2, Gray::Black);
                canvas.line({at.x + side * 9, at.y + 18}, {at.x + side * 13, at.y + 21}, 2, Gray::Black);
            }
        }
        break;
    case Garland::Leaves:
        draw_leaf(canvas, at.x, at.y + 10, 10, dark ? 4 : -4);
        break;
    }
}

// A garland across the top of the page, `top` the content's top edge, in
// swags about 100 px wide; none over Pip's head, so its hat stands clear.
void draw_garland(Canvas &canvas, int top, int cx, Garland kind)
{
    const int width = canvas.width();
    const int swags = std::max(3, width / 100);
    int index = 0;
    for (int i = 0; i < swags; ++i) {
        const int x0 = i * width / swags + 3;
        const int x1 = (i + 1) * width / swags - 3;
        const int mid = (x0 + x1) / 2;
        if (std::abs(mid - cx) < 112) {
            continue;  // Pip's head and hat
        }
        const Point a = {x0, top + 5};
        const Point b = {x1, top + 5};
        const Point bend = {mid, top + 5 + 26};  // sags about 13 px
        canvas.quad_curve(a, bend, b, kind == Garland::Lights ? 2 : 3, Gray::Black);
        canvas.fill_circle(a.x, a.y, 3, Gray::Black);
        canvas.fill_circle(b.x, b.y, 3, Gray::Black);
        for (double t : {0.2, 0.5, 0.8}) {
            draw_hanging(canvas, kind, on_curve(a, bend, b, t), index++);
        }
    }
}

// A cobweb in a top corner, `side` -1 for the left, +1 for the right.
void draw_cobweb(Canvas &canvas, Point corner, int size, int side)
{
    Point threads[4];
    for (int k = 0; k < 4; ++k) {
        const double a = k * kPi / 6;  // 0, 30, 60 and 90 degrees into the page
        threads[k] = {corner.x - side * static_cast<int>(size * std::cos(a)),
                      corner.y + static_cast<int>(size * std::sin(a))};
        canvas.line(corner, threads[k], 2, Gray::Black);
    }
    for (int ring = 1; ring <= 3; ++ring) {
        for (int k = 0; k < 3; ++k) {
            const Point p = {corner.x + (threads[k].x - corner.x) * ring / 3, corner.y + (threads[k].y - corner.y) * ring / 3};
            const Point q = {corner.x + (threads[k + 1].x - corner.x) * ring / 3,
                             corner.y + (threads[k + 1].y - corner.y) * ring / 3};
            const Point sag = {(p.x + q.x) / 2 + (corner.x - (p.x + q.x) / 2) / 6,
                               (p.y + q.y) / 2 + (corner.y - (p.y + q.y) / 2) / 6};
            canvas.quad_curve(p, sag, q, 2, Gray::Black);
        }
    }
}

void draw_spider(Canvas &canvas, int x, int top, int y)
{
    canvas.line({x, top}, {x, y}, 2, Gray::Black);
    for (int side : {-1, 1}) {
        for (int i = 0; i < 4; ++i) {
            const int ly = y - 3 + i * 3;
            canvas.quad_curve({x, ly}, {x + side * 10, ly - 7 + i * 2}, {x + side * 14, ly + 4 + i}, 2, Gray::Black);
        }
    }
    canvas.fill_ellipse(x, y + 2, 7, 8, Gray::Black);
    canvas.fill_circle(x - 3, y + 1, 2, Gray::White);
    canvas.fill_circle(x + 3, y + 1, 2, Gray::White);
}

void draw_cake(Canvas &canvas, int x, int base)
{
    canvas.line({x - 34, base - 2}, {x + 34, base - 2}, 4, Gray::Black);  // the plate
    outlined_rect(canvas, {x - 27, base - 34, 54, 31}, 3);
    canvas.fill_rect({x - 27, base - 34, 54, 9}, Gray::Black);  // frosting, dripping
    for (int dx : {-18, -4, 12}) {
        canvas.fill_circle(x + dx, base - 25, 4, Gray::Black);
    }
    for (int dx = -18; dx <= 18; dx += 9) {
        canvas.fill_circle(x + dx, base - 12, 2, Gray::Black);  // sprinkles
    }
    outlined_rect(canvas, {x - 4, base - 54, 9, 21}, 2);  // a candle
    canvas.line({x - 3, base - 46}, {x + 3, base - 50}, 2, Gray::Black);
    canvas.line({x - 3, base - 39}, {x + 3, base - 43}, 2, Gray::Black);
    canvas.fill_ellipse(x, base - 61, 4, 7, Gray::Black);  // its flame
    canvas.fill_ellipse(x, base - 59, 1, 3, Gray::White);
}

void draw_gift(Canvas &canvas, int x, int base)
{
    outlined_rect(canvas, {x - 26, base - 38, 52, 38}, 3);
    canvas.fill_rect({x - 4, base - 38, 9, 38}, Gray::Black);
    outlined_rect(canvas, {x - 30, base - 48, 60, 12}, 3);  // the lid
    canvas.fill_rect({x - 4, base - 48, 9, 12}, Gray::Black);
    for (int side : {-1, 1}) {  // the bow
        canvas.stroke_ellipse(x + side * 11, base - 55, 10, 7, 3, Gray::Black);
    }
    canvas.fill_circle(x, base - 52, 5, Gray::Black);
}

void draw_eggshell(Canvas &canvas, int x, int base)
{
    // The bottom half of Pip's egg, its top broken in a zigzag, and the cap beside it.
    canvas.set_clip({x - 30, base - 30, 61, 31});
    outlined_ellipse(canvas, x, base - 26, 26, 26, 3);
    canvas.clear_clip();
    for (int i = 0; i < 6; ++i) {
        const int x0 = x - 26 + i * 9;
        canvas.line({x0, base - 26 + (i % 2) * 8}, {x0 + 9, base - 26 + ((i + 1) % 2) * 8}, 3, Gray::Black);
    }
    canvas.fill_rect({x - 23, base - 22, 47, 4}, Gray::White);  // clear the half-ellipse's top line
    for (int i = 0; i < 6; ++i) {
        const int x0 = x - 26 + i * 9;
        canvas.line({x0, base - 26 + (i % 2) * 8}, {x0 + 9, base - 26 + ((i + 1) % 2) * 8}, 3, Gray::Black);
    }
    for (int dx : {-12, 6}) {
        canvas.fill_circle(x + dx, base - 10, 3, Gray::Black);  // speckles
    }
    canvas.fill_circle(x + 16, base - 16, 2, Gray::Black);
}

void draw_horn(Canvas &canvas, int x, int base)
{
    // A party horn lying on its side, with its curly streamer.
    const Point mouth = {x - 30, base - 12};
    fill_triangle(canvas, mouth, {x + 18, base - 30}, {x + 18, base - 2}, Gray::White);
    outline_triangle(canvas, mouth, {x + 18, base - 30}, {x + 18, base - 2}, 3, Gray::Black);
    for (int i = 1; i <= 3; ++i) {
        const int sx = mouth.x + 12 * i;
        const int half = 14 * (sx - mouth.x) / 48;
        canvas.line({sx, base - 16 - half}, {sx, base - 16 + half + 2}, 4, Gray::Black);
    }
    canvas.fill_rect({mouth.x - 6, base - 15, 8, 6}, Gray::Black);  // the mouthpiece
    canvas.quad_curve({x + 18, base - 16}, {x + 34, base - 34}, {x + 24, base - 42}, 3, Gray::Black);
    canvas.quad_curve({x + 24, base - 42}, {x + 14, base - 50}, {x + 28, base - 58}, 3, Gray::Black);
}

void draw_clock(Canvas &canvas, int x, int base)
{
    // An alarm clock at midnight: bells on top, both hands at twelve.
    for (int side : {-1, 1}) {
        canvas.fill_circle(x + side * 18, base - 54, 7, Gray::Black);
        canvas.line({x + side * 16, base - 6}, {x + side * 22, base}, 4, Gray::Black);  // its feet
    }
    outlined_ellipse(canvas, x, base - 30, 26, 26, 4);
    for (int i = 0; i < 12; ++i) {
        const double a = i * kPi / 6;
        canvas.fill_circle(x + static_cast<int>(19 * std::cos(a)), base - 30 + static_cast<int>(19 * std::sin(a)),
                           i % 3 == 0 ? 3 : 1, Gray::Black);
    }
    canvas.line({x, base - 30}, {x, base - 46}, 4, Gray::Black);
    canvas.line({x + 1, base - 30}, {x + 1, base - 40}, 6, Gray::Black);
    canvas.fill_circle(x, base - 30, 4, Gray::Black);
}

void draw_envelope(Canvas &canvas, int x, int base)
{
    const Rect body = {x - 30, base - 38, 60, 38};
    outlined_rect(canvas, body, 3);
    canvas.line({body.x + 2, body.y + 2}, {x, base - 16}, 3, Gray::Black);
    canvas.line({body.x + body.w - 3, body.y + 2}, {x, base - 16}, 3, Gray::Black);
    draw_heart(canvas, x, base - 16, 16, Gray::Black);  // the seal
}

void draw_big_heart(Canvas &canvas, int x, int base)
{
    draw_heart(canvas, x, base - 34, 60, Gray::Black);
    draw_heart(canvas, x, base - 35, 44, Gray::White);
    draw_heart(canvas, x, base - 36, 26, Gray::Black);
}

void draw_rainbow(Canvas &canvas, int x, int base)
{
    canvas.set_clip({x - 36, base - 44, 73, 34});
    for (int r : {32, 22}) {
        canvas.stroke_ellipse(x, base - 10, r, r, 5, Gray::Black);
    }
    canvas.stroke_ellipse(x, base - 10, 27, 27, 1, Gray::Black);
    canvas.clear_clip();
    for (int side : {-1, 1}) {  // a cloud at each end
        for (int dx : {-8, 2, 10}) {
            canvas.fill_circle(x + side * 28 + dx, base - 9 - (dx == 2 ? 4 : 0), 8, Gray::Black);
        }
        for (int dx : {-8, 2, 10}) {
            canvas.fill_circle(x + side * 28 + dx, base - 9 - (dx == 2 ? 4 : 0), 5, Gray::White);
        }
    }
}

void draw_pot_of_gold(Canvas &canvas, int x, int base)
{
    for (const Point c : {Point{x - 13, base - 38}, Point{x + 13, base - 38}, Point{x, base - 42},
                          Point{x - 6, base - 49}, Point{x + 7, base - 48}}) {
        outlined_ellipse(canvas, c.x, c.y, 7, 7, 2);  // coins heaped up
    }
    canvas.fill_ellipse(x, base - 16, 27, 17, Gray::Black);
    canvas.fill_round_rect({x - 29, base - 36, 58, 9}, 4, Gray::Black);  // the rim
    for (int side : {-1, 1}) {
        canvas.fill_rect({x + side * 16 - 3, base - 4, 7, 4}, Gray::Black);  // feet
    }
    canvas.line({x - 16, base - 22}, {x - 8, base - 16}, 2, Gray::White);  // a glint
    draw_twinkle(canvas, x + 26, base - 54, 6);
}

void draw_tulips(Canvas &canvas, int x, int base)
{
    for (const Point head : {Point{x - 12, base - 44}, Point{x + 12, base - 34}}) {
        canvas.line({head.x, head.y + 8}, {head.x + (head.x < x ? 4 : -4), base}, 3, Gray::Black);
        canvas.fill_ellipse(head.x, head.y, 9, 10, Gray::Black);
        for (int dx : {-9, 0, 9}) {  // three petal tips
            fill_triangle(canvas, {head.x + dx - 4, head.y - 2}, {head.x + dx + 4, head.y - 2}, {head.x + dx, head.y - 14},
                          Gray::Black);
        }
    }
    canvas.quad_curve({x - 4, base}, {x - 26, base - 10}, {x - 28, base - 26}, 4, Gray::Black);  // leaves
    canvas.quad_curve({x + 4, base}, {x + 24, base - 6}, {x + 30, base - 20}, 4, Gray::Black);
    canvas.line({x - 34, base}, {x + 34, base}, 3, Gray::Black);
}

void draw_basket(Canvas &canvas, int x, int base)
{
    // Eggs peeking out, then the basket in front, and its handle.
    canvas.set_clip({x - 40, base - 70, 81, 47});
    canvas.stroke_ellipse(x, base - 26, 24, 34, 4, Gray::Black);
    canvas.clear_clip();
    canvas.fill_ellipse(x - 10, base - 30, 9, 12, Gray::Black);
    outlined_ellipse(canvas, x + 9, base - 32, 9, 12, 3);
    canvas.line({x + 3, base - 32}, {x + 15, base - 36}, 2, Gray::Black);
    fill_triangle(canvas, {x - 28, base - 26}, {x + 28, base - 26}, {x + 22, base}, Gray::White);
    fill_triangle(canvas, {x - 28, base - 26}, {x + 22, base}, {x - 22, base}, Gray::White);
    canvas.line({x - 28, base - 26}, {x + 28, base - 26}, 3, Gray::Black);
    canvas.line({x + 28, base - 26}, {x + 22, base}, 3, Gray::Black);
    canvas.line({x + 22, base}, {x - 22, base}, 3, Gray::Black);
    canvas.line({x - 22, base}, {x - 28, base - 26}, 3, Gray::Black);
    for (int y = base - 18; y < base; y += 8) {  // the weave
        canvas.line({x - 24, y}, {x + 24, y}, 2, Gray::Black);
    }
    for (int dx = -14; dx <= 14; dx += 14) {
        canvas.line({x + dx, base - 26}, {x + dx * 4 / 5, base}, 2, Gray::Black);
    }
}

void draw_rocket(Canvas &canvas, int x, int base)
{
    canvas.line({x, base}, {x, base - 18}, 3, Gray::Black);  // its stick
    outlined_rect(canvas, {x - 8, base - 52, 17, 34}, 3);
    canvas.fill_rect({x - 8, base - 42, 17, 6}, Gray::Black);
    canvas.fill_rect({x - 8, base - 30, 17, 6}, Gray::Black);
    fill_triangle(canvas, {x - 10, base - 52}, {x + 11, base - 52}, {x, base - 70}, Gray::Black);
    for (int side : {-1, 1}) {
        fill_triangle(canvas, {x + side * 8, base - 30}, {x + side * 8, base - 18}, {x + side * 17, base - 16}, Gray::Black);
    }
    draw_burst(canvas, x + 22, base - 78, 4, 11, 8);  // a spark above
}

void draw_flag(Canvas &canvas, int x, int base)
{
    canvas.line({x - 26, base}, {x - 26, base - 70}, 4, Gray::Black);  // the pole
    canvas.fill_circle(x - 26, base - 72, 4, Gray::Black);
    const Rect flag = {x - 24, base - 66, 52, 32};
    canvas.fill_rect(flag, Gray::White);
    for (int i = 0; i < 4; ++i) {
        canvas.fill_rect({flag.x, flag.y + 2 + i * 8, flag.w, 4}, Gray::Black);  // stripes
    }
    canvas.fill_rect({flag.x, flag.y, 22, 16}, Gray::Black);  // the canton, with stars
    for (int i = 0; i < 6; ++i) {
        canvas.fill_circle(flag.x + 5 + (i % 3) * 6, flag.y + 4 + (i / 3) * 7, 1, Gray::White);
    }
    canvas.stroke_rect(flag, 2, Gray::Black);
}

void draw_ghost(Canvas &canvas, int x, int base)
{
    // A black silhouette, then the white ghost inside it: a round head and a
    // scalloped hem.
    canvas.fill_ellipse(x, base - 40, 25, 26, Gray::Black);
    canvas.fill_rect({x - 25, base - 40, 51, 30}, Gray::Black);
    for (int k = -1; k <= 1; ++k) {
        canvas.fill_circle(x + k * 17, base - 10, 9, Gray::Black);
    }
    canvas.fill_ellipse(x, base - 40, 22, 23, Gray::White);
    canvas.fill_rect({x - 22, base - 40, 45, 30}, Gray::White);
    for (int k = -1; k <= 1; ++k) {
        canvas.fill_circle(x + k * 17, base - 10, 6, Gray::White);
    }
    for (int side : {-1, 1}) {
        canvas.fill_ellipse(x + side * 9, base - 42, 4, 6, Gray::Black);
    }
    canvas.stroke_ellipse(x, base - 28, 5, 6, 3, Gray::Black);  // "ooo"
}

void draw_jack_o_lantern(Canvas &canvas, int x, int base)
{
    const int py = base - 26;
    canvas.line({x, py - 24}, {x + 5, py - 36}, 6, Gray::Black);  // the stem
    canvas.fill_ellipse(x, py, 34, 26, Gray::White);
    canvas.stroke_ellipse(x, py, 34, 26, 4, Gray::Black);
    canvas.quad_curve({x, py - 24}, {x - 22, py}, {x, py + 24}, 2, Gray::Black);
    canvas.quad_curve({x, py - 24}, {x + 22, py}, {x, py + 24}, 2, Gray::Black);
    for (int side : {-1, 1}) {  // carved eyes
        fill_triangle(canvas, {x + side * 6, py - 4}, {x + side * 20, py - 4}, {x + side * 13, py - 15}, Gray::Black);
    }
    fill_triangle(canvas, {x - 4, py + 2}, {x + 4, py + 2}, {x, py - 4}, Gray::Black);  // the nose
    canvas.set_clip({x - 22, py + 4, 45, 16});
    canvas.fill_ellipse(x, py + 4, 20, 14, Gray::Black);  // a grin
    canvas.clear_clip();
    canvas.fill_rect({x - 8, py + 4, 6, 5}, Gray::White);  // teeth
    canvas.fill_rect({x + 3, py + 4, 6, 5}, Gray::White);
}

void draw_pie(Canvas &canvas, int x, int base)
{
    fill_triangle(canvas, {x - 34, base - 14}, {x + 34, base - 14}, {x + 27, base}, Gray::Black);  // the dish
    fill_triangle(canvas, {x - 34, base - 14}, {x + 27, base}, {x - 27, base}, Gray::Black);
    outlined_ellipse(canvas, x, base - 16, 34, 11, 3);  // the crust
    canvas.set_clip({x - 30, base - 25, 61, 18});
    for (int dx = -24; dx <= 24; dx += 12) {  // a lattice
        canvas.line({x + dx - 6, base - 25}, {x + dx + 6, base - 7}, 2, Gray::Black);
        canvas.line({x + dx + 6, base - 25}, {x + dx - 6, base - 7}, 2, Gray::Black);
    }
    canvas.clear_clip();
    for (int side : {-1, 1}) {  // steam
        canvas.quad_curve({x + side * 8, base - 30}, {x + side * 14, base - 40}, {x + side * 6, base - 48}, 2, Gray::Black);
    }
}

void draw_turkey(Canvas &canvas, int x, int base)
{
    // A round little turkey: a fan of tail feathers, a body, a head and a wattle.
    for (int i = -2; i <= 2; ++i) {
        const double a = -kPi / 2 + i * 0.42;
        const Point tip = {x + static_cast<int>(32 * std::cos(a)), base - 26 + static_cast<int>(32 * std::sin(a))};
        canvas.line({x, base - 26}, tip, 18, Gray::Black);
        if (i % 2 == 0) {
            canvas.line({x, base - 26}, tip, 11, Gray::White);
        }
    }
    outlined_ellipse(canvas, x, base - 18, 18, 17, 3);
    outlined_ellipse(canvas, x + 2, base - 38, 10, 10, 3);
    canvas.fill_circle(x - 1, base - 40, 2, Gray::Black);
    canvas.fill_circle(x + 6, base - 40, 2, Gray::Black);
    fill_triangle(canvas, {x + 1, base - 36}, {x + 7, base - 36}, {x + 4, base - 31}, Gray::Black);  // the beak
    canvas.fill_ellipse(x + 8, base - 30, 2, 5, Gray::Black);  // the wattle
    for (int side : {-1, 1}) {
        canvas.line({x + side * 6, base - 2}, {x + side * 8, base + 2}, 3, Gray::Black);
    }
}

void draw_tree(Canvas &canvas, int x, int base)
{
    canvas.fill_rect({x - 6, base - 18, 13, 18}, Gray::Black);  // the trunk
    const int tiers[3][3] = {{base - 104, 18, base - 76}, {base - 86, 25, base - 52}, {base - 64, 31, base - 18}};
    for (const auto &tier : tiers) {
        fill_triangle(canvas, {x, tier[0]}, {x - tier[1], tier[2]}, {x + tier[1], tier[2]}, Gray::Black);
    }
    // Tinsel and baubles in white on the dark tree.
    canvas.quad_curve({x - 14, base - 80}, {x, base - 70}, {x + 16, base - 84}, 2, Gray::White);
    canvas.quad_curve({x - 22, base - 56}, {x, base - 46}, {x + 24, base - 60}, 2, Gray::White);
    canvas.quad_curve({x - 26, base - 30}, {x, base - 20}, {x + 28, base - 34}, 2, Gray::White);
    for (const Point b : {Point{x - 6, base - 90}, Point{x + 9, base - 66}, Point{x - 12, base - 42},
                          Point{x + 14, base - 26}, Point{x - 2, base - 32}}) {
        canvas.fill_circle(b.x, b.y, 3, Gray::White);
    }
    draw_star(canvas, x, base - 108, 12, Gray::Black);
    draw_star(canvas, x, base - 107, 6, Gray::White);
}

void draw_snowman(Canvas &canvas, int x, int base)
{
    for (int side : {-1, 1}) {  // stick arms
        canvas.line({x + side * 12, base - 58}, {x + side * 30, base - 72}, 3, Gray::Black);
        canvas.line({x + side * 24, base - 68}, {x + side * 30, base - 64}, 2, Gray::Black);
    }
    outlined_ellipse(canvas, x, base - 22, 23, 22, 3);
    outlined_ellipse(canvas, x, base - 57, 16, 16, 3);
    outlined_ellipse(canvas, x, base - 84, 12, 12, 3);
    canvas.fill_rect({x - 14, base - 74, 28, 6}, Gray::Black);  // a scarf
    canvas.fill_rect({x + 6, base - 72, 6, 14}, Gray::Black);
    for (int dy : {-62, -52, -30, -16}) {
        canvas.fill_circle(x, base + dy, 2, Gray::Black);  // coal buttons
    }
    canvas.fill_circle(x - 4, base - 87, 2, Gray::Black);
    canvas.fill_circle(x + 4, base - 87, 2, Gray::Black);
    fill_triangle(canvas, {x, base - 84}, {x, base - 80}, {x + 11, base - 82}, Gray::Black);  // the carrot
    canvas.fill_rect({x - 9, base - 110, 18, 16}, Gray::Black);  // a top hat
    canvas.fill_rect({x - 14, base - 96, 28, 4}, Gray::Black);
}

}  // namespace

void draw_holiday_scene(Canvas &canvas, int cx, int cy, int top, pet::Occasion occasion)
{
    using pet::Occasion;
    // Corner pieces stand by Pip's feet; sprinkles go beside it, clear of the
    // garland and the corner pieces.
    const int left = cx - 152;
    const int right = cx + 152;
    const int base = cy + 100;
    switch (occasion) {
    case Occasion::Birthday:
    case Occasion::HatchDay:
        draw_garland(canvas, top, cx, Garland::Pennants);
        draw_balloon(canvas, cx - 158, cy - 96, true);
        draw_balloon(canvas, cx + 156, cy - 104, false);
        draw_confetti(canvas, {Point{cx - 134, cy - 130}, Point{cx + 136, cy - 140}, Point{cx - 170, cy - 20},
                               Point{cx + 170, cy - 30}, Point{cx - 132, cy - 2}});
        if (occasion == Occasion::Birthday) {
            draw_cake(canvas, left, base);
        } else {
            draw_eggshell(canvas, left, base);
        }
        draw_gift(canvas, right, base);
        break;
    case Occasion::NewYear:
        draw_garland(canvas, top, cx, Garland::Stars);
        draw_burst(canvas, cx - 156, cy - 104, 8, 22, 10);
        draw_burst(canvas, cx + 154, cy - 96, 8, 22, 10);
        draw_confetti(canvas, {Point{cx - 168, cy - 30}, Point{cx + 168, cy - 24}, Point{cx - 132, cy - 2},
                               Point{cx + 134, cy - 150}});
        draw_horn(canvas, left, base);
        draw_clock(canvas, right, base);
        break;
    case Occasion::Valentines:
        draw_garland(canvas, top, cx, Garland::Hearts);
        draw_heart(canvas, cx - 156, cy - 100, 22, Gray::Black);
        draw_heart(canvas, cx + 154, cy - 110, 18, Gray::Black);
        draw_heart(canvas, cx - 136, cy - 34, 14, Gray::Black);
        draw_heart(canvas, cx + 166, cy - 40, 14, Gray::Black);
        draw_envelope(canvas, left, base);
        draw_big_heart(canvas, right, base);
        break;
    case Occasion::StPatricks:
        draw_garland(canvas, top, cx, Garland::Shamrocks);
        draw_shamrock(canvas, cx - 156, cy - 108, 24, Gray::Black);
        draw_shamrock(canvas, cx + 152, cy - 100, 22, Gray::Black);
        draw_shamrock(canvas, cx - 140, cy - 40, 16, Gray::Black);
        draw_rainbow(canvas, left, base);
        draw_pot_of_gold(canvas, right, base);
        break;
    case Occasion::Easter:
        draw_garland(canvas, top, cx, Garland::Eggs);
        draw_flower(canvas, cx - 156, cy - 100, 8);
        draw_flower(canvas, cx + 154, cy - 108, 7);
        draw_flower(canvas, cx + 166, cy - 34, 6);
        draw_tulips(canvas, left, base);
        draw_basket(canvas, right, base);
        break;
    case Occasion::IndependenceDay:
        draw_garland(canvas, top, cx, Garland::Stars);
        draw_burst(canvas, cx - 154, cy - 104, 8, 24, 12);
        draw_burst(canvas, cx + 152, cy - 92, 6, 18, 8);
        draw_star(canvas, cx - 136, cy - 34, 8, Gray::Black);
        draw_star(canvas, cx + 168, cy - 140, 7, Gray::Black);
        draw_rocket(canvas, left, base);
        draw_flag(canvas, right, base);
        break;
    case Occasion::Halloween:
        // Cobwebs in the top corners; a smaller one where the corner is over
        // the words (landscape), to keep clear of the headline.
        draw_cobweb(canvas, {0, top + 1}, 74, -1);
        draw_cobweb(canvas, {canvas.width() - 1, top + 1}, canvas.width() - 1 > cx + 200 ? 42 : 74, 1);
        draw_spider(canvas, cx + 132, top + 1, cy - 100);
        draw_bat(canvas, cx - 150, cy - 100, 2);
        draw_bat(canvas, cx + 160, cy - 30, 1);
        draw_ghost(canvas, left, base);
        draw_jack_o_lantern(canvas, right, base);
        break;
    case Occasion::Thanksgiving:
        draw_garland(canvas, top, cx, Garland::Leaves);
        draw_leaf(canvas, cx - 154, cy - 104, 15, 6);
        draw_leaf(canvas, cx + 152, cy - 112, 14, -5);
        draw_leaf(canvas, cx - 138, cy - 30, 12, -6);
        draw_leaf(canvas, cx + 166, cy - 40, 12, 5);
        draw_pie(canvas, left, base);
        draw_turkey(canvas, right, base);
        break;
    case Occasion::WinterHolidays:
        draw_garland(canvas, top, cx, Garland::Lights);
        for (const Point p : {Point{cx - 150, cy - 108}, Point{cx + 160, cy - 100}, Point{cx + 166, cy - 50},
                              Point{cx - 172, cy - 54}}) {
            draw_flake(canvas, p.x, p.y, 9, 3);
        }
        for (const Point p : {Point{cx - 124, cy - 98}, Point{cx + 170, cy - 108}, Point{cx - 160, cy - 90}}) {
            canvas.fill_circle(p.x, p.y, 3, Gray::Black);
        }
        draw_tree(canvas, left - 2, base);
        draw_snowman(canvas, right + 2, base);
        break;
    case Occasion::None:
        break;
    }
}

namespace {

// The sleep screen's sky for an outfit (more pizazz, 2026-11-20): a few
// things to match, in the spots the winter snow uses.
void draw_sleep_sky(Canvas &canvas, int cx, int cy, Outfit outfit)
{
    const Point spots[4] = {{cx + 40, cy - 190}, {cx - 160, cy - 140}, {cx + 150, cy - 60}, {cx - 72, cy - 212}};
    switch (outfit) {
    case Outfit::Scarf:
        for (const Point p : spots) {
            draw_flake(canvas, p.x, p.y, 9, 3);
        }
        break;
    case Outfit::PartyHat:
        // Two balloons drifting up, and confetti.
        for (int i : {0, 1}) {
            const Point p = spots[i];
            canvas.quad_curve({p.x, p.y + 14}, {p.x - 6, p.y + 26}, {p.x + 2, p.y + 38}, 2, Gray::Dark);
            canvas.fill_ellipse(p.x, p.y, 12, 14, Gray::Black);
            canvas.fill_ellipse(p.x, p.y, 9, 11, i == 0 ? Gray::Light : Gray::Dark);
            canvas.fill_ellipse(p.x - 4, p.y - 5, 2, 3, Gray::White);
        }
        for (int i : {2, 3}) {
            canvas.line({spots[i].x - 5, spots[i].y - 4}, {spots[i].x + 5, spots[i].y + 4}, 4, Gray::Dark);
            canvas.line({spots[i].x + 12, spots[i].y + 2}, {spots[i].x + 18, spots[i].y - 6}, 4, Gray::Black);
        }
        break;
    case Outfit::Hearts:
        for (const Point p : spots) {
            draw_heart(canvas, p.x, p.y, 18, Gray::Dark);
        }
        break;
    case Outfit::Shamrock:
        for (const Point p : spots) {
            draw_shamrock(canvas, p.x, p.y, 18, Gray::Dark);
        }
        break;
    case Outfit::BunnyEars:
        // Blossoms in the night air.
        for (const Point p : spots) {
            for (int i = 0; i < 5; ++i) {
                const double a = -kPi / 2 + i * 2 * kPi / 5;
                canvas.fill_circle(p.x + static_cast<int>(6 * std::cos(a)), p.y + static_cast<int>(6 * std::sin(a)), 4,
                                   Gray::Light);
            }
            canvas.fill_circle(p.x, p.y, 3, Gray::Dark);
        }
        break;
    case Outfit::StarHat:
        draw_burst(canvas, spots[0].x, spots[0].y, 6, 18, 10);
        draw_burst(canvas, spots[1].x, spots[1].y, 5, 14, 8);
        draw_star(canvas, spots[2].x, spots[2].y, 8, Gray::Dark);
        draw_star(canvas, spots[3].x, spots[3].y, 7, Gray::Dark);
        break;
    case Outfit::WitchHat:
        draw_bat(canvas, spots[0].x + 16, spots[0].y + 10, 2);  // clear of the twinkle
        draw_bat(canvas, spots[1].x, spots[1].y, 2);
        draw_bat(canvas, spots[3].x, spots[3].y + 6, 1);
        break;
    case Outfit::PilgrimHat:
        draw_leaf(canvas, spots[0].x, spots[0].y, 12, 5);
        draw_leaf(canvas, spots[1].x, spots[1].y, 12, -5);
        draw_leaf(canvas, spots[2].x, spots[2].y, 10, 4);
        draw_leaf(canvas, spots[3].x, spots[3].y, 10, -4);
        break;
    case Outfit::None:
        break;
    }
}

// One patch's motif on the quilt, in dark gray, for the season: hearts as
// always, or pumpkins, snowflakes, shamrocks, stars, eggs or leaves.
void draw_quilt_motif(Canvas &canvas, int hx, int hy, Outfit outfit)
{
    switch (outfit) {
    case Outfit::PartyHat:
    case Outfit::StarHat:
        draw_star(canvas, hx, hy + 1, 10, Gray::Dark);
        break;
    case Outfit::Shamrock:
        draw_shamrock(canvas, hx - 1, hy - 1, 15, Gray::Dark);
        break;
    case Outfit::BunnyEars:
        canvas.fill_ellipse(hx, hy, 7, 9, Gray::Dark);
        canvas.line({hx - 5, hy + 1}, {hx - 2, hy - 2}, 2, Gray::White);
        canvas.line({hx - 2, hy - 2}, {hx + 2, hy + 1}, 2, Gray::White);
        canvas.line({hx + 2, hy + 1}, {hx + 5, hy - 2}, 2, Gray::White);
        break;
    case Outfit::WitchHat:
        canvas.fill_ellipse(hx, hy + 2, 10, 8, Gray::Dark);
        canvas.line({hx, hy - 6}, {hx + 2, hy - 10}, 3, Gray::Black);
        canvas.line({hx - 4, hy - 4}, {hx - 4, hy + 8}, 1, Gray::Light);
        canvas.line({hx + 4, hy - 4}, {hx + 4, hy + 8}, 1, Gray::Light);
        break;
    case Outfit::PilgrimHat:
        canvas.fill_ellipse(hx, hy, 9, 5, Gray::Dark);
        canvas.line({hx - 9, hy}, {hx + 11, hy}, 1, Gray::Light);
        canvas.line({hx + 9, hy}, {hx + 13, hy + 3}, 2, Gray::Dark);
        break;
    case Outfit::Scarf:
        draw_flake(canvas, hx, hy, 9, 3, Gray::Dark);
        break;
    case Outfit::Hearts:
    case Outfit::None:
        canvas.fill_circle(hx - 4, hy - 2, 5, Gray::Dark);
        canvas.fill_circle(hx + 4, hy - 2, 5, Gray::Dark);
        canvas.line({hx - 7, hy + 1}, {hx, hy + 8}, 4, Gray::Dark);
        canvas.line({hx + 7, hy + 1}, {hx, hy + 8}, 4, Gray::Dark);
        break;
    }
}

}  // namespace

void draw_snoozing_pip(Canvas &canvas, int cx, int cy, Outfit outfit)
{
    // The night: a sleepy moon, twinkles and a few dots.
    draw_moon(canvas, cx - 112, cy - 170, 38);
    draw_twinkle(canvas, cx + 6, cy - 200, 12);
    draw_twinkle(canvas, cx - 172, cy - 86, 8);
    draw_twinkle(canvas, cx + 92, cy - 214, 7);
    for (const Point dot : {Point{cx - 44, cy - 214}, Point{cx + 54, cy - 166}, Point{cx - 178, cy - 200},
                            Point{cx - 40, cy - 140}}) {
        canvas.fill_circle(dot.x, dot.y, 3, Gray::Black);
    }

    // A plump pillow behind Pip's head.
    const Rect pillow = {cx - 178, cy - 40, 356, 96};
    outlined_round_rect(canvas, pillow, 44, Gray::Light, 5);
    for (int side : {-1, 1}) {
        canvas.quad_curve({cx + side * 150, cy - 18}, {cx + side * 136, cy + 6}, {cx + side * 150, cy + 30}, 3,
                          Gray::Dark);
    }

    // Pip's antennae, flopped over in sleep: one onto the pillow, one bent.
    // Bunny ears stand in for them; winter brings snow.
    if (outfit != Outfit::BunnyEars) {
        canvas.quad_curve({cx - 40, cy - 70}, {cx - 76, cy - 126}, {cx - 128, cy - 52}, 5, Gray::Black);
        canvas.fill_circle(cx - 128, cy - 52, 11, Gray::Black);
        canvas.quad_curve({cx + 40, cy - 70}, {cx + 58, cy - 150}, {cx + 100, cy - 120}, 5, Gray::Black);
        canvas.fill_circle(cx + 100, cy - 120, 11, Gray::Black);
    }
    draw_sleep_sky(canvas, cx, cy, outfit);
    draw_outfit_behind(canvas, cx, cy, outfit, true);
    const Rect body = {cx - 104, cy - 84, 208, 168};
    canvas.fill_round_rect(body, 74, Gray::White);
    canvas.stroke_round_rect(body, 74, kOutline, Gray::Black);
    // Closed eyes, soft blush with its little marks, and a snoring "o".
    for (int side : {-1, 1}) {
        const int ex = cx + side * kEyeDx;
        const int ey = cy + kEyeDy;
        canvas.quad_curve({ex - 13, ey}, {ex, ey + 12}, {ex + 13, ey}, 5, Gray::Black);
        canvas.fill_ellipse(cx + side * 62, cy + 15, 16, 10, Gray::Light);
    }
    draw_cheeks(canvas, cx, cy);
    canvas.quad_curve({cx - 9, cy + 20}, {cx, cy + 28}, {cx + 9, cy + 20}, 4, Gray::Black);  // a content little smile
    draw_outfit_front(canvas, cx, cy, outfit, true);  // on its head (a scarf goes under the quilt)

    // The quilt, pulled up to Pip's chest and running off the bottom: a
    // patchwork of light and white squares with stitching, under a folded
    // white cuff.
    const int top = cy + 46;
    const Rect quilt = {cx - 182, top, 364, 240};
    outlined_round_rect(canvas, quilt, 30, Gray::White, 5);
    const Rect inside = quilt.inset(5);
    canvas.set_clip(inside);
    constexpr int kPatch = 46;
    for (int row = 0; row * kPatch < inside.h; ++row) {
        for (int col = 0; col * kPatch < inside.w; ++col) {
            const int hx = inside.x + col * kPatch + kPatch / 2;
            const int hy = inside.y + 24 + row * kPatch + kPatch / 2;
            if ((row + col) % 2 == 0) {
                canvas.fill_rect({inside.x + col * kPatch, inside.y + 24 + row * kPatch, kPatch, kPatch}, Gray::Light);
                if (outfit == Outfit::Hearts) {
                    draw_heart(canvas, hx, hy, 16, Gray::White);  // Valentine's: hearts on every patch
                }
            } else {
                draw_quilt_motif(canvas, hx, hy, outfit);  // a tiny heart, or the season's
            }
        }
    }
    for (int col = 1; col * kPatch < inside.w; ++col) {
        draw_stitches(canvas, {inside.x + col * kPatch, inside.y + 24}, {inside.x + col * kPatch, inside.y + inside.h},
                      Gray::Dark);
    }
    for (int row = 1; row * kPatch < inside.h; ++row) {
        draw_stitches(canvas, {inside.x, inside.y + 24 + row * kPatch}, {inside.x + inside.w, inside.y + 24 + row * kPatch},
                      Gray::Dark);
    }
    canvas.clear_clip();
    // The cuff: the quilt's top edge, folded over.
    outlined_round_rect(canvas, {quilt.x - 4, top - 6, quilt.w + 8, 36}, 16, Gray::White, 5);
    draw_stitches(canvas, {quilt.x + 14, top + 12}, {quilt.x + quilt.w - 14, top + 12}, Gray::Dark);
    // Paws holding the cuff.
    for (int side : {-1, 1}) {
        canvas.fill_ellipse(cx + side * 52, top + 4, 21, 15, Gray::Black);
        canvas.fill_ellipse(cx + side * 52, top + 4, 16, 10, Gray::White);
    }

    // Z's drifting up from Pip, clear of the bent antenna.
    draw_z(canvas, cx + 126, cy - 106, 18, 4);
    draw_z(canvas, cx + 146, cy - 152, 26, 5);
    draw_z(canvas, cx + 168, cy - 206, 34, 6);
}

void draw_pip(Canvas &canvas, int cx, int cy, Expression expression, Outfit outfit)
{
    // Antennae first, so the head covers their roots. Bunny ears stand in for them.
    draw_outfit_behind(canvas, cx, cy, outfit, false);
    for (int side : {-1, 1}) {
        if (outfit == Outfit::BunnyEars) {
            break;
        }
        const Point root = {cx + side * 40, cy - 70};
        const Point tip = {cx + side * 74, cy - 134};
        canvas.quad_curve(root, {cx + side * 44, cy - 120}, tip, 5, Gray::Black);
        canvas.fill_circle(tip.x, tip.y, 11, Gray::Black);
    }

    // Side nubs and feet sit behind the body.
    for (int side : {-1, 1}) {
        const int nx = cx + side * 102;
        canvas.fill_ellipse(nx, cy + 22, 20, 26, Gray::White);
        canvas.stroke_ellipse(nx, cy + 22, 20, 26, 5, Gray::Black);
        canvas.fill_ellipse(cx + side * 46, cy + 86, 28, 12, Gray::Black);
    }

    const Rect body = {cx - 104, cy - 84, 208, 168};
    canvas.fill_round_rect(body, 74, Gray::White);
    canvas.stroke_round_rect(body, 74, kOutline, Gray::Black);

    draw_eyes(canvas, cx, cy, expression);
    draw_mouth(canvas, cx, cy, expression);
    draw_cheeks(canvas, cx, cy);

    if (expression == Expression::Sleepy) {
        canvas.draw_text(cx + 96, cy - 96, "z", gfx::fonts::ui_sans_bold_22, Gray::Black);
        canvas.draw_text(cx + 116, cy - 122, "Z", gfx::fonts::ui_sans_bold_22, Gray::Black);
    }
    if (expression == Expression::Proud) {
        draw_sparkle(canvas, cx - 128, cy - 60, 9);
        draw_sparkle(canvas, cx + 132, cy - 30, 7);
        draw_sparkle(canvas, cx + 112, cy - 92, 5);
    }
    draw_outfit_front(canvas, cx, cy, outfit, false);
}

}  // namespace pip::ui
