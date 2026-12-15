#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "pip/gfx/canvas.h"
#include "pip/gfx/picture.h"
#include "pip/state/screen.h"
#include "pip/ui/chrome.h"
#include "pip/ui/hit.h"
#include "pip/ui/refresh.h"

namespace pip::ui {

inline constexpr int kTargetImagesRow = 1200;  // + the row on the page, 0-9
inline constexpr int kTargetImagesUp = 1210;
inline constexpr int kTargetImagesDown = 1211;
inline constexpr int kTargetImagesPhone = 1212;  // open the phone page, where pictures are sent from
inline constexpr int kTargetImagesPhoneStop = 1213;
inline constexpr int kTargetImagesSleepPip = 1214;  // what the sleep screen shows
inline constexpr int kTargetImagesSleepPicture = 1215;
inline constexpr int kTargetImagesSleepBoth = 1216;
inline constexpr int kTargetImagesSleepBook = 1217;  // the cover of the book being read
inline constexpr int kTargetImagesChange = 1218;     // steps through when the sleep picture changes
inline constexpr int kTargetImagesPicture = 1220;  // a tap on a picture: its bar, or not
inline constexpr int kTargetImagesBack = 1221;
inline constexpr int kTargetImagesPrevious = 1222;
inline constexpr int kTargetImagesNext = 1223;
inline constexpr int kTargetImagesSleepThis = 1224;  // this picture for the sleep screen
inline constexpr int kTargetImagesFirst = kTargetImagesRow;
inline constexpr int kTargetImagesLast = kTargetImagesSleepThis;
inline constexpr int kImagesMaxRows = 10;

// What the Images tool shows besides its own pictures: the phone page and
// the sleep choice (which the shell keeps).
struct ImagesView {
    PortalView portal;
    state::SleepShow sleep = state::SleepShow::Pip;
    const std::string *sleep_picture = nullptr;  // the chosen picture's file
    state::PictureChange change = state::PictureChange::Never;
};

// The Images tool (plan §4.5): the pictures on the card (pip/images, sent
// from the phone page as .p2b), each shown whole in four grays; tapping one
// brings up a bar to go back, step through them, or choose it for the sleep
// screen. The list also chooses what the sleep screen shows. The caller
// looks at the card and loads pictures when asked through take_request().
class ImagesScreen {
public:
    enum class Request : uint8_t { None, Scan, Show };
    enum class Shelf : uint8_t { Looking, NoCard, Ready };
    struct Entry {
        std::string file;
        bool portrait = false;
    };

    void reset();  // the list, looking at the card again
    // Up one level: the picture to the list. False at the list.
    bool back();
    RefreshHint activate(int target);
    // The previous (-1) or next (+1) picture while one is shown.
    RefreshHint step(int delta);
    // OK on a shown picture: its bar, or not.
    RefreshHint toggle_bar();

    bool full_screen() const { return view_ == View::Picture; }
    // The shown picture's shape, for how the frame lies.
    bool picture_portrait() const { return info_.portrait(); }
    // What the sleep choice applies to: the picture shown.
    const std::string *current() const;

    void set_shelf(Shelf shelf, std::vector<Entry> entries);
    const std::vector<Entry> &entries() const { return entries_; }
    // The picture to load for a Show request.
    const std::string *wanted() const;
    // The caller loaded it (pixels stay valid until the next Show or reset)...
    void shown(const uint8_t *pixels, const gfx::PictureInfo &info);
    // ...or couldn't.
    void failed(std::string line);
    Request take_request();

    void render(gfx::Canvas &canvas, HitList &targets, const ImagesView &view);

private:
    enum class View : uint8_t { List, Picture };

    void render_list(gfx::Canvas &canvas, HitList &targets, const ImagesView &view);
    void render_picture(gfx::Canvas &canvas, HitList &targets);
    int pages() const;

    View view_ = View::List;
    Shelf shelf_ = Shelf::Looking;
    std::vector<Entry> entries_;
    int page_ = 0;
    int rows_ = 5;        // rows on the list page last drawn
    int index_ = -1;      // the picture shown, or asked for
    bool bar_ = false;    // the picture's bar is up
    std::string note_;    // why a picture didn't show
    const uint8_t *pixels_ = nullptr;
    gfx::PictureInfo info_;
    Request request_ = Request::None;
};

}  // namespace pip::ui
