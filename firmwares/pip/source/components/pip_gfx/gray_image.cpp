#include "pip/gfx/gray_image.h"

#include <algorithm>
#include <cstring>

namespace pip::gfx {
namespace {

constexpr char kMagic[4] = {'P', 'I', 'P', 'G'};
constexpr uint8_t kVersion = 1;

// Where output pixel i of a line takes its value from. Shrinking: the average
// of the `count` input pixels from `first`. Growing: between `first` and the
// one after, `weight` 256ths of the way (0 means `first` alone).
struct Span {
    int first;
    int count;
    int weight;
};

// Worked out once for a whole pass: 64-bit division is a library call on the
// ESP32-S3, and two for each pixel made a sleep cover take seconds.
std::vector<Span> spans_for(int in_n, int out_n)
{
    std::vector<Span> spans(static_cast<size_t>(out_n));
    for (int i = 0; i < out_n; ++i) {
        if (out_n <= in_n) {
            const int a = static_cast<int>(static_cast<int64_t>(i) * in_n / out_n);
            const int b = std::max(a + 1, static_cast<int>(static_cast<int64_t>(i + 1) * in_n / out_n));
            spans[i] = {a, b - a, 0};
            continue;
        }
        // Output pixel i's center, in input pixels, in 256ths.
        const int64_t centre = (static_cast<int64_t>(2 * i + 1) * in_n * 256) / (2 * static_cast<int64_t>(out_n)) - 128;
        const int64_t pos = std::max<int64_t>(0, centre);
        int j = static_cast<int>(pos >> 8);
        int f = static_cast<int>(pos & 255);
        if (j >= in_n - 1) {
            j = in_n - 1;
            f = 0;
        }
        spans[i] = {j, 1, f};
    }
    return spans;
}

uint8_t average(uint32_t sum, uint32_t count)
{
    return static_cast<uint8_t>((sum + count / 2) / count);
}

uint8_t blend(int a, int b, int weight)
{
    return static_cast<uint8_t>((a * (256 - weight) + b * weight + 128) >> 8);
}

void put_u16(uint8_t *at, int value)
{
    at[0] = static_cast<uint8_t>(value & 0xFF);
    at[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

int get_u16(const uint8_t *at)
{
    return at[0] | (at[1] << 8);
}

}  // namespace

Size fit_size(int width, int height, int box_w, int box_h)
{
    if (width <= 0 || height <= 0 || box_w <= 0 || box_h <= 0) {
        return {0, 0};
    }
    int w = box_w;
    int h = static_cast<int>((static_cast<int64_t>(height) * box_w + width / 2) / width);
    if (h > box_h) {
        h = box_h;
        w = static_cast<int>((static_cast<int64_t>(width) * box_h + height / 2) / height);
    }
    return {std::clamp(w, 1, box_w), std::clamp(h, 1, box_h)};
}

GrayImage resample(const GrayView &image, int width, int height)
{
    GrayImage out;
    if (image.empty() || width <= 0 || height <= 0) {
        return out;
    }
    // Across first, then down. Both passes walk rows, never columns: on the
    // device the pixels are in PSRAM, where a column misses the cache at
    // every step.
    const bool shrink_x = width <= image.width;
    const std::vector<Span> xs = spans_for(image.width, width);
    std::vector<uint8_t> across(static_cast<size_t>(width) * image.height);
    for (int y = 0; y < image.height; ++y) {
        const uint8_t *in = image.pixels + static_cast<size_t>(y) * image.width;
        uint8_t *to = across.data() + static_cast<size_t>(y) * width;
        for (int x = 0; x < width; ++x) {
            const Span &s = xs[x];
            if (shrink_x) {
                uint32_t sum = 0;
                for (int j = 0; j < s.count; ++j) {
                    sum += in[s.first + j];
                }
                to[x] = average(sum, static_cast<uint32_t>(s.count));
            } else {
                to[x] = s.weight == 0 ? in[s.first] : blend(in[s.first], in[s.first + 1], s.weight);
            }
        }
    }
    out.width = width;
    out.height = height;
    out.pixels.resize(static_cast<size_t>(width) * height);
    const bool shrink_y = height <= image.height;
    const std::vector<Span> ys = spans_for(image.height, height);
    std::vector<uint32_t> sums(shrink_y ? static_cast<size_t>(width) : 0);
    for (int y = 0; y < height; ++y) {
        const Span &s = ys[y];
        const uint8_t *row = across.data() + static_cast<size_t>(s.first) * width;
        uint8_t *to = out.pixels.data() + static_cast<size_t>(y) * width;
        if (!shrink_y) {
            if (s.weight == 0) {
                std::memcpy(to, row, static_cast<size_t>(width));
            } else {
                for (int x = 0; x < width; ++x) {
                    to[x] = blend(row[x], row[x + width], s.weight);
                }
            }
            continue;
        }
        std::fill(sums.begin(), sums.end(), 0u);
        for (int j = 0; j < s.count; ++j, row += width) {
            for (int x = 0; x < width; ++x) {
                sums[x] += row[x];
            }
        }
        for (int x = 0; x < width; ++x) {
            to[x] = average(sums[x], static_cast<uint32_t>(s.count));
        }
    }
    return out;
}

Rect draw_gray(Canvas &canvas, const GrayView &image, const Rect &box, Tones tones)
{
    if (image.empty() || box.empty()) {
        return {};
    }
    const Size size = fit_size(image.width, image.height, box.w, box.h);
    const Rect at = {box.x + (box.w - size.w) / 2, box.y + (box.h - size.h) / 2, size.w, size.h};
    GrayImage scaled;
    GrayView source = image;
    if (size.w != image.width || size.h != image.height) {
        scaled = resample(image, size.w, size.h);
        source = view_of(scaled);
    }
    // Error diffusion: this row and the next two (Atkinson reaches two rows
    // down), with two pixels of margin on each side.
    const int w = size.w;
    const int row_len = w + 4;
    std::vector<int> errors(static_cast<size_t>(3) * row_len, 0);
    int *rows[3] = {errors.data() + 2, errors.data() + row_len + 2, errors.data() + 2 * row_len + 2};
    for (int y = 0; y < size.h; ++y) {
        int *here = rows[0];
        int *next = rows[1];
        int *after = rows[2];
        const uint8_t *line = source.pixels + static_cast<size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            const int value = line[x] + here[x];
            int level;
            int shown;
            if (tones == Tones::Four) {
                level = std::clamp((value + 42) / 85, 0, 3);
                shown = level * 85;
            } else {
                level = value >= 128 ? 3 : 0;
                shown = level == 3 ? 255 : 0;
            }
            canvas.set_pixel(at.x + x, at.y + y, static_cast<Gray>(level));
            const int error = value - shown;
            if (tones == Tones::Four) {
                here[x + 1] += error * 7 / 16;
                next[x - 1] += error * 3 / 16;
                next[x] += error * 5 / 16;
                next[x + 1] += error / 16;
            } else {
                const int eighth = error / 8;  // six eighths passed on: Atkinson's crisper look
                here[x + 1] += eighth;
                here[x + 2] += eighth;
                next[x - 1] += eighth;
                next[x] += eighth;
                next[x + 1] += eighth;
                after[x] += eighth;
            }
        }
        std::fill(here - 2, here + w + 2, 0);
        rows[0] = next;
        rows[1] = after;
        rows[2] = here;
    }
    return at;
}

std::string gray_to_bytes(const GrayImage &image)
{
    std::string out(kGrayHeaderBytes + image.pixels.size(), '\0');
    auto *bytes = reinterpret_cast<uint8_t *>(out.data());
    std::memcpy(bytes, kMagic, sizeof(kMagic));
    bytes[4] = kVersion;
    put_u16(bytes + 8, image.width);
    put_u16(bytes + 10, image.height);
    if (!image.pixels.empty()) {
        std::memcpy(bytes + kGrayHeaderBytes, image.pixels.data(), image.pixels.size());
    }
    return out;
}

bool parse_gray_header(const uint8_t *data, size_t size, int &width, int &height)
{
    if (data == nullptr || size < kGrayHeaderBytes || std::memcmp(data, kMagic, sizeof(kMagic)) != 0 ||
        data[4] != kVersion) {
        return false;
    }
    width = get_u16(data + 8);
    height = get_u16(data + 10);
    return width > 0 && height > 0 && width <= kMaxGraySide && height <= kMaxGraySide;
}

bool gray_from_bytes(std::string_view bytes, GrayImage &image)
{
    int width = 0;
    int height = 0;
    const auto *data = reinterpret_cast<const uint8_t *>(bytes.data());
    if (!parse_gray_header(data, bytes.size(), width, height) ||
        bytes.size() != kGrayHeaderBytes + static_cast<size_t>(width) * height) {
        return false;
    }
    image.width = width;
    image.height = height;
    image.pixels.assign(data + kGrayHeaderBytes, data + bytes.size());
    return true;
}

}  // namespace pip::gfx
