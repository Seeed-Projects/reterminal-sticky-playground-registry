#include "pip/ui/images_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "pip/gfx/fonts.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kLeft = 24;
constexpr int kHeaderY = 58;
constexpr int kHeaderH = 52;
constexpr int kRowsTop = 118;
constexpr int kRowHeight = 52;
constexpr int kBarHeight = 84;

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 4, box.y - 6, box.w + 8, box.h + 12});
}

}  // namespace

void ImagesScreen::reset()
{
    view_ = View::List;
    shelf_ = Shelf::Looking;
    request_ = Request::Scan;
    page_ = 0;
    index_ = -1;
    bar_ = false;
    pixels_ = nullptr;
    note_.clear();
}

bool ImagesScreen::back()
{
    if (view_ != View::Picture) {
        return false;
    }
    view_ = View::List;
    bar_ = false;
    pixels_ = nullptr;
    return true;
}

int ImagesScreen::pages() const
{
    const int per_page = std::max(1, rows_);
    return std::max(1, (static_cast<int>(entries_.size()) + per_page - 1) / per_page);
}

RefreshHint ImagesScreen::activate(int target)
{
    if (target >= kTargetImagesRow && target < kTargetImagesRow + kImagesMaxRows) {
        const int index = page_ * rows_ + (target - kTargetImagesRow);
        if (index >= static_cast<int>(entries_.size())) {
            return RefreshHint::None;
        }
        index_ = index;
        view_ = View::Picture;
        bar_ = false;
        pixels_ = nullptr;
        note_.clear();
        request_ = Request::Show;
        return RefreshHint::Picture;
    }
    switch (target) {
    case kTargetImagesUp:
    case kTargetImagesDown:
        page_ = std::clamp(page_ + (target == kTargetImagesDown ? 1 : -1), 0, pages() - 1);
        return RefreshHint::Page;
    case kTargetImagesPicture:
        return toggle_bar();
    case kTargetImagesBack:
        back();
        return RefreshHint::Page;
    case kTargetImagesPrevious:
    case kTargetImagesNext:
        return step(target == kTargetImagesNext ? 1 : -1);
    default:
        return RefreshHint::None;
    }
}

RefreshHint ImagesScreen::step(int delta)
{
    const int count = static_cast<int>(entries_.size());
    if (view_ != View::Picture || count < 2) {
        return RefreshHint::None;
    }
    index_ = ((index_ + delta) % count + count) % count;
    pixels_ = nullptr;
    request_ = Request::Show;
    return RefreshHint::Picture;
}

RefreshHint ImagesScreen::toggle_bar()
{
    if (view_ != View::Picture) {
        return RefreshHint::None;
    }
    bar_ = !bar_;
    return RefreshHint::Picture;  // drawn over the grays: a gray refresh keeps them
}

const std::string *ImagesScreen::current() const
{
    return view_ == View::Picture && index_ >= 0 && index_ < static_cast<int>(entries_.size())
               ? &entries_[static_cast<size_t>(index_)].file
               : nullptr;
}

const std::string *ImagesScreen::wanted() const
{
    return index_ >= 0 && index_ < static_cast<int>(entries_.size()) ? &entries_[static_cast<size_t>(index_)].file
                                                                     : nullptr;
}

void ImagesScreen::set_shelf(Shelf shelf, std::vector<Entry> entries)
{
    // Keep showing the same picture if it's still there.
    const std::string showing = current() != nullptr ? *current() : std::string();
    shelf_ = shelf;
    entries_ = std::move(entries);
    index_ = -1;
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (!showing.empty() && entries_[i].file == showing) {
            index_ = static_cast<int>(i);
        }
    }
    if (view_ == View::Picture && index_ < 0) {
        back();
    }
    page_ = std::clamp(page_, 0, pages() - 1);
}

void ImagesScreen::shown(const uint8_t *pixels, const gfx::PictureInfo &info)
{
    pixels_ = pixels;
    info_ = info;
}

void ImagesScreen::failed(std::string line)
{
    view_ = View::List;
    bar_ = false;
    pixels_ = nullptr;
    note_ = std::move(line);
}

ImagesScreen::Request ImagesScreen::take_request()
{
    const Request request = request_;
    request_ = Request::None;
    return request;
}

void ImagesScreen::render(Canvas &canvas, HitList &targets, const ImagesView &view)
{
    if (view_ == View::Picture) {
        render_picture(canvas, targets);
        // The sleep choice for this one, on its bar.
        if (bar_) {
            const Rect slot = {canvas.width() - 12 - 220, canvas.height() - kBarHeight + 14, 220, 56};
            const std::string *mine = current();
            const bool chosen = mine != nullptr && state::shows_picture(view.sleep) && view.sleep_picture != nullptr &&
                                *view.sleep_picture == *mine;
            if (chosen) {
                draw_text_centered(canvas, slot, slot.y + 36, "Shown while asleep", fonts::ui_sans_20, Gray::Black);
            } else {
                add_button(canvas, targets, kTargetImagesSleepThis, slot, "Sleep with this", false);
            }
            // Last: the rest of the picture toggles the bar; the buttons above win.
            targets.add(kTargetImagesPicture, {0, 0, canvas.width(), canvas.height() - kBarHeight});
        }
        return;
    }
    render_list(canvas, targets, view);
}

void ImagesScreen::render_picture(Canvas &canvas, HitList &targets)
{
    const bool fits = pixels_ != nullptr && info_.width == canvas.width() && info_.height == canvas.height();
    if (fits) {
        std::memcpy(canvas.data(), pixels_, gfx::kGrayFrameBytes);
    } else {
        canvas.clear(Gray::White);
        draw_text_centered(canvas, {0, 0, canvas.width(), canvas.height()}, canvas.height() / 2, "Getting it...",
                           fonts::ui_sans_26, Gray::Black);
    }
    if (!bar_) {
        targets.add(kTargetImagesPicture, {0, 0, canvas.width(), canvas.height()});
        return;
    }
    // The bar, over the picture's foot: Back, the previous and next pictures,
    // and (added by render()) the sleep choice.
    const int top = canvas.height() - kBarHeight;
    canvas.fill_rect({0, top, canvas.width(), kBarHeight}, Gray::White);
    canvas.fill_rect({0, top, canvas.width(), 2}, Gray::Black);
    const int y = top + 14;
    add_button(canvas, targets, kTargetImagesBack, {12, y, 90, 56}, "Back", false);
    if (entries_.size() > 1) {
        add_button(canvas, targets, kTargetImagesPrevious, {110, y, 60, 56}, "<", false);
        add_button(canvas, targets, kTargetImagesNext, {178, y, 60, 56}, ">", false);
    }
}

void ImagesScreen::render_list(Canvas &canvas, HitList &targets, const ImagesView &view)
{
    const bool portrait = is_portrait(canvas);
    const int right = canvas.width() - kLeft;
    const int bottom = tab_top(canvas);
    canvas.draw_text(kLeft, 100, "Pictures", fonts::ui_sans_bold_40, Gray::Black);

    // The phone page, where pictures come from.
    const PortalView &portal = view.portal;
    int header_right = right;
    if (portal.open || portal.joining) {
        add_button(canvas, targets, kTargetImagesPhoneStop, {right - 120, kHeaderY, 120, kHeaderH}, "Stop", false);
        header_right = right - 136;
    } else {
        add_button(canvas, targets, kTargetImagesPhone, {right - 190, kHeaderY, 190, kHeaderH}, "Phone page", true);
        header_right = right - 206;
    }

    // What the sleep screen shows: the label, then four choices (two rows of
    // two upright, where four in a row are too narrow for their names), and
    // below them, while a picture is shown and there are others to change
    // to, when it changes.
    const bool have_picture = view.sleep_picture != nullptr && !view.sleep_picture->empty();
    const bool changing = state::shows_picture(view.sleep) && have_picture && shelf_ == Shelf::Ready &&
                          entries_.size() >= 2;
    const int footer = bottom - 16 - kHeaderH;  // portrait's page arrows
    const int choice_h = portrait ? kHeaderH : 50;
    const int choice_step = choice_h + 12;
    const int choice_rows = (portrait ? 2 : 1) + (changing ? 1 : 0);
    const int last_row = portrait ? footer - 14 - kHeaderH : bottom - 12 - 50;
    const int choice_y = last_row - (choice_rows - 1) * choice_step;  // the first row
    const int choices_x = portrait ? kLeft : kLeft + 176;
    const int choice_w = portrait ? (right - kLeft - 12) / 2 : 120;
    canvas.draw_text(kLeft, portrait ? choice_y - 12 : choice_y + 34, "When asleep", fonts::ui_sans_bold_22,
                     Gray::Black);
    if (changing) {
        const char *label = "The same picture";
        switch (view.change) {
        case state::PictureChange::EachSleep:
            label = "A new picture each sleep";
            break;
        case state::PictureChange::Hourly:
            label = "A new picture every hour";
            break;
        case state::PictureChange::Daily:
            label = "A new picture every day";
            break;
        case state::PictureChange::Never:
            break;
        }
        const int columns = portrait ? 2 : 4;
        add_button(canvas, targets, kTargetImagesChange,
                   {choices_x, last_row, columns * choice_w + (columns - 1) * 12, choice_h}, label, false);
    }
    const struct {
        int id;
        const char *label;
        state::SleepShow show;
        bool needs_picture;
    } choices[] = {{kTargetImagesSleepPip, "Pip", state::SleepShow::Pip, false},
                   {kTargetImagesSleepPicture, "Picture", state::SleepShow::Picture, true},
                   {kTargetImagesSleepBoth, "Both", state::SleepShow::PictureWithPip, true},
                   {kTargetImagesSleepBook, "Book", state::SleepShow::Book, false}};
    for (int i = 0; i < 4; ++i) {
        const int column = portrait ? i % 2 : i;
        const int row = portrait ? i / 2 : 0;
        const Rect box = {choices_x + column * (choice_w + 12), choice_y + row * choice_step, choice_w, choice_h};
        if (choices[i].needs_picture && !have_picture) {
            canvas.stroke_round_rect(box, 16, 1, Gray::Black);  // chosen from a picture first
            draw_text_centered(canvas, box, box.y + box.h / 2 + 8, choices[i].label, fonts::ui_sans_20, Gray::Black);
        } else {
            add_button(canvas, targets, choices[i].id, box, choices[i].label, view.sleep == choices[i].show);
        }
    }

    // The phone page's address and PIN (the PIN on a line of its own), or
    // why a picture didn't show, above the choices.
    const int line_y = choice_y - (portrait ? 46 : 14);
    int text_top = line_y + 8;  // where the rows must end
    if (portal.open) {
        char line[96];
        std::snprintf(line, sizeof(line), "On your phone: http://pip.local or http://%s", portal.address);
        const int lines = portrait ? 2 : 1;
        const int first = line_y - 30 - (lines - 1) * fonts::ui_sans_20.line_height;
        canvas.draw_wrapped(kLeft, first, right - kLeft, lines, line, fonts::ui_sans_20, Gray::Black);
        std::snprintf(line, sizeof(line), "PIN %s", portal.pin);
        canvas.draw_text(kLeft, line_y, line, fonts::ui_sans_bold_22, Gray::Black);
        text_top = first - fonts::ui_sans_20.ascent;
    } else if (portal.joining) {
        canvas.draw_text(kLeft, line_y, "Joining your Wi-Fi for the phone page...", fonts::ui_sans_20, Gray::Black);
        text_top = line_y - fonts::ui_sans_20.ascent;
    } else if (!note_.empty()) {
        canvas.draw_text(kLeft, line_y, fit_text(note_, fonts::ui_sans_20, right - kLeft).c_str(), fonts::ui_sans_20,
                         Gray::Black);
        text_top = line_y - fonts::ui_sans_20.ascent;
    }

    const int rows_bottom = text_top - 8;
    rows_ = std::clamp((rows_bottom - kRowsTop) / kRowHeight, 1, kImagesMaxRows);
    switch (shelf_) {
    case Shelf::Looking:
        canvas.draw_text(kLeft, kRowsTop + 40, "Looking at the card...", fonts::ui_sans_26, Gray::Black);
        return;
    case Shelf::NoCard:
        canvas.draw_wrapped(kLeft, kRowsTop + 40, right - kLeft, 3,
                            "Pictures live on Pip's microSD card, in pip/images. Put one in to keep them.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    case Shelf::Ready:
        break;
    }
    if (entries_.empty()) {
        canvas.draw_wrapped(kLeft, kRowsTop + 40, right - kLeft, portrait ? 5 : 3,
                            "No pictures yet. Tap Phone page, then send them from the Pictures part of the page: it "
                            "crops each one and turns it into Pip's four grays.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    const int count = static_cast<int>(entries_.size());
    page_ = std::clamp(page_, 0, pages() - 1);
    if (pages() > 1) {
        const int y = portrait ? footer : kHeaderY;
        const int arrows_right = portrait ? right : header_right;
        const Rect down = {arrows_right - 64, y, 64, kHeaderH};
        const Rect up = {arrows_right - 136, y, 64, kHeaderH};
        if (page_ > 0) {
            add_button(canvas, targets, kTargetImagesUp, up, "↑", false);
        }
        if (page_ < pages() - 1) {
            add_button(canvas, targets, kTargetImagesDown, down, "↓", false);
        }
        char label[24];
        std::snprintf(label, sizeof(label), "%d/%d", page_ + 1, pages());
        canvas.draw_text(up.x - 12 - gfx::text_width(fonts::ui_sans_20, label), y + 34, label, fonts::ui_sans_20,
                         Gray::Black);
    }
    for (int row = 0; row < rows_; ++row) {
        const int index = page_ * rows_ + row;
        if (index >= count) {
            break;
        }
        const Entry &entry = entries_[static_cast<size_t>(index)];
        const int y = kRowsTop + row * kRowHeight;
        const char *shape = entry.portrait ? "upright" : "sideways";
        const bool sleeping = state::shows_picture(view.sleep) && view.sleep_picture != nullptr &&
                              *view.sleep_picture == entry.file;
        char detail[40];
        std::snprintf(detail, sizeof(detail), "%s%s", sleeping ? "asleep · " : "", shape);
        const int detail_w = gfx::text_width(fonts::ui_sans_20, detail);
        canvas.draw_text(right - detail_w, y + 33, detail, fonts::ui_sans_20, Gray::Black);
        std::string name = entry.file.substr(0, entry.file.size() - 4);  // without ".p2b"
        name = fit_text(name, fonts::ui_sans_bold_22, right - kLeft - detail_w - 24);
        canvas.draw_text(kLeft, y + 33, name.c_str(), fonts::ui_sans_bold_22, Gray::Black);
        canvas.fill_rect({kLeft, y + kRowHeight - 1, right - kLeft, 1}, Gray::Black);
        targets.add(kTargetImagesRow + row, {0, y, canvas.width(), kRowHeight});
    }
}

}  // namespace pip::ui
