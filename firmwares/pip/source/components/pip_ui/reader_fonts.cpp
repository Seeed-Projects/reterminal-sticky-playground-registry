#include "pip/ui/reader_fonts.h"

#include <algorithm>

#include "pip/gfx/fonts.h"

namespace pip::ui {
namespace {

namespace fonts = gfx::fonts;

struct SizeFonts {
    const gfx::Font *regular;
    const gfx::Font *italic;
    const gfx::Font *bold;
    const gfx::Font *heading;
    int margin_x;
};

// Headings are bold, a size up.
constexpr SizeFonts kSizes[kReaderSizes] = {
    {&fonts::book_serif_18, &fonts::book_serif_italic_18, &fonts::book_serif_bold_18, &fonts::book_serif_bold_20, 22},
    {&fonts::book_serif_20, &fonts::book_serif_italic_20, &fonts::book_serif_bold_20, &fonts::book_serif_bold_23, 24},
    {&fonts::book_serif_23, &fonts::book_serif_italic_23, &fonts::book_serif_bold_23, &fonts::book_serif_bold_26, 24},
    {&fonts::book_serif_26, &fonts::book_serif_italic_26, &fonts::book_serif_bold_26, &fonts::book_serif_bold_30, 26},
};

}  // namespace

books::PageSpec reader_spec(int size)
{
    const SizeFonts &f = kSizes[std::clamp(size, 0, kReaderSizes - 1)];
    books::PageSpec spec;
    spec.width = gfx::kScreenHeight;  // portrait
    spec.height = gfx::kScreenWidth;
    spec.margin_x = f.margin_x;
    spec.margin_top = 24;
    spec.margin_bottom = 46;
    spec.fonts.regular = f.regular;
    spec.fonts.italic = f.italic;
    spec.fonts.bold = f.bold;
    spec.fonts.bold_italic = f.bold;
    spec.fonts.heading = f.heading;
    return spec;
}

int reader_size_px(int size)
{
    return kSizes[std::clamp(size, 0, kReaderSizes - 1)].regular->size_px;
}

}  // namespace pip::ui
