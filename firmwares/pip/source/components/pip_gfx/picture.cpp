#include "pip/gfx/picture.h"

#include <cstring>

namespace pip::gfx {
namespace {

constexpr char kMagic[4] = {'P', 'I', 'P', '2'};
constexpr size_t kMaxStem = 48;

int read_u16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

bool allowed(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' ||
           c == '_' || c == '(' || c == ')';
}

}  // namespace

bool parse_picture_header(const uint8_t *data, size_t size, PictureInfo &info)
{
    if (data == nullptr || size < kPictureHeaderBytes || std::memcmp(data, kMagic, 4) != 0 || data[4] != 1) {
        return false;
    }
    const int width = read_u16(data + 8);
    const int height = read_u16(data + 10);
    const bool whole_screen = (width == kScreenWidth && height == kScreenHeight) ||
                              (width == kScreenHeight && height == kScreenWidth);
    if (!whole_screen) {
        return false;
    }
    info.width = width;
    info.height = height;
    return true;
}

void write_picture_header(const PictureInfo &info, uint8_t *out)
{
    std::memset(out, 0, kPictureHeaderBytes);
    std::memcpy(out, kMagic, 4);
    out[4] = 1;
    out[8] = static_cast<uint8_t>(info.width & 0xFF);
    out[9] = static_cast<uint8_t>(info.width >> 8);
    out[10] = static_cast<uint8_t>(info.height & 0xFF);
    out[11] = static_cast<uint8_t>(info.height >> 8);
}

std::string picture_name(std::string_view name)
{
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string_view::npos) {
        name.remove_prefix(slash + 1);
    }
    const size_t dot = name.rfind('.');
    if (dot != std::string_view::npos && dot > 0) {
        name = name.substr(0, dot);
    }
    std::string stem;
    for (const char c : name) {
        if (allowed(c)) {
            stem += c;
        } else if (stem.empty() || stem.back() != '_') {
            stem += '_';
        }
        if (stem.size() >= kMaxStem) {
            break;
        }
    }
    const auto edge = [](char c) { return c == ' ' || c == '_'; };
    while (!stem.empty() && edge(stem.back())) {
        stem.pop_back();
    }
    size_t start = 0;
    while (start < stem.size() && edge(stem[start])) {
        ++start;
    }
    stem.erase(0, start);
    return (stem.empty() ? std::string("picture") : stem) + ".p2b";
}

bool is_picture_name(std::string_view name)
{
    return name.size() > 4 && name.size() <= kMaxStem + 4 && picture_name(name) == name;
}

void draw_shrunk(Canvas &target, const Canvas &source, const Rect &from, int factor, int x, int y)
{
    if (factor < 1) {
        return;
    }
    const int cells = factor * factor;
    for (int by = 0; by + factor <= from.h; by += factor) {
        for (int bx = 0; bx + factor <= from.w; bx += factor) {
            int sum = 0;
            for (int dy = 0; dy < factor; ++dy) {
                for (int dx = 0; dx < factor; ++dx) {
                    sum += static_cast<int>(source.pixel(from.x + bx + dx, from.y + by + dy));
                }
            }
            const int level = (sum * 2 + cells) / (2 * cells);  // the nearest of 0-3
            target.set_pixel(x + bx / factor, y + by / factor, static_cast<Gray>(level));
        }
    }
}

}  // namespace pip::gfx
