#pragma once

#include <cstddef>
#include <functional>
#include <string>

#include "pip/gfx/picture.h"
#include "pip/ui/shell.h"

// Pictures on the card (plan §4.5): pip/images/*.p2b, sent from the phone
// page, shown by the Images tool and chosen for the sleep screen. The phone
// page reaches them from the web server's task; a lock keeps it and the main
// task apart, and the page loses the card before sleep.
namespace pip::pictures {

// Before the phone page can start: the lock and the picture buffer.
void init();
// The card is mounted: the phone page may use it.
void card_ready();
// Before sleep or a restart: the phone page stops using the card.
void close_for_sleep();

// On the main task: the Images tool's requests, pictures that came or went,
// and a sleep choice made on the phone page. `card` mounts the card if it
// can and says whether it is there.
void service(pip::ui::Shell &shell, const std::function<bool()> &card);
// Just before render_sleep(): loads the chosen sleep picture and hands it to
// the shell (snoozing Pip when there's none or it won't load). With
// `advance`, the next picture on the card takes its place first, when there
// are two or more and it loads (the pictures taking turns, plan §4.5).
// Returns how many pictures the card has; 0 when the sleep screen shows none.
size_t prepare_sleep(pip::ui::Shell &shell, bool advance);
// A timer wake's turn of the pictures, with nothing else running (no lock or
// shell; the card mounted): the picture after `current` loaded into `pixels`
// (a whole frame), skipping any that won't load. Returns its file, or ""
// when none does; `count` is how many the card has.
std::string load_next(const std::string &current, uint8_t *pixels, gfx::PictureInfo &info, size_t &count);

// The phone page's hooks (pip::net::PageHooks), on the web server's task.
// {"card":true,"portrait":true,"sleep":"both","picture":"Cat.p2b",
//  "pictures":[{"file":"Cat.p2b","width":480,"height":800}]}; "" when busy.
std::string web_list();
bool web_upload(const std::string &name, const std::string &bytes, std::string &saved, std::string &problem);
bool web_read(const std::string &name, std::string &bytes);
bool web_delete(const std::string &name, std::string &problem);
bool web_sleep(const std::string &show, const std::string &picture, std::string &problem);

}  // namespace pip::pictures
