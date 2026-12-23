#pragma once

#include "pip/books/layout.h"

namespace pip::ui {

// The reader's text sizes, smallest first; kReaderDefaultSize to start.
inline constexpr int kReaderSizes = 4;
inline constexpr int kReaderDefaultSize = 1;

// The page shape (portrait, 480 x 800, with room for the footer) and the
// Noto Serif fonts for a text size.
books::PageSpec reader_spec(int size);
// The size's body text in px, for the menu ("20 px").
int reader_size_px(int size);

}  // namespace pip::ui
