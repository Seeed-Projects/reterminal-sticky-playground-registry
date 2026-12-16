#include "pip/ui/qr.h"

#include <cstdint>

#include "qrcodegen.h"

namespace pip::ui {
namespace {

constexpr int kMaxVersion = 10;  // 57 modules: far more than a Wi-Fi code needs
constexpr int kQuiet = 4;        // the white border scanners expect

}  // namespace

int draw_qr(gfx::Canvas &canvas, int x, int y, int max_size, const char *text)
{
    uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
    uint8_t scratch[qrcodegen_BUFFER_LEN_FOR_VERSION(kMaxVersion)];
    if (!qrcodegen_encodeText(text, scratch, code, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, kMaxVersion,
                              qrcodegen_Mask_AUTO, true)) {
        return 0;
    }
    const int modules = qrcodegen_getSize(code);
    const int pixel = max_size / (modules + 2 * kQuiet);
    if (pixel < 2) {
        return 0;
    }
    const int side = pixel * (modules + 2 * kQuiet);
    canvas.fill_rect({x, y, side, side}, gfx::Gray::White);
    for (int row = 0; row < modules; ++row) {
        for (int col = 0; col < modules; ++col) {
            if (qrcodegen_getModule(code, col, row)) {
                canvas.fill_rect({x + (kQuiet + col) * pixel, y + (kQuiet + row) * pixel, pixel, pixel},
                                 gfx::Gray::Black);
            }
        }
    }
    return side;
}

}  // namespace pip::ui
