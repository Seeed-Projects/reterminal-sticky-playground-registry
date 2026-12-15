#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/net/status.h"
#include "pip/state/zone.h"
#include "pip/ui/chrome.h"
#include "pip/ui/hit.h"

// The Settings tab: a list of sections, as Seeed's own firmware and CrossPoint
// have theirs (the user's choice, 2026-11-23), each opening its page: Wi-Fi,
// Clock, Screen, Voice notes, Phone page and About.
namespace pip::ui {

// The network service's status (pip/net/status.h), read as is.
using NetActivity = net::Activity;
using NetView = net::Status;

inline constexpr int kTargetWifiSetup = 400;  // add a network through the setup hotspot
inline constexpr int kTargetClockSync = 401;
inline constexpr int kTargetWifiForget = 402;  // every network and the key (asks first)
inline constexpr int kTargetForgetConfirm = 403;
inline constexpr int kTargetForgetCancel = 404;
inline constexpr int kTargetSetupCancel = 405;
inline constexpr int kTargetZoneChange = 406;  // open the phone page to set the time zone
inline constexpr int kTargetPhoneStop = 407;
inline constexpr int kTargetNetworks = 408;    // the saved networks
inline constexpr int kTargetNetworksBack = 409;
inline constexpr int kTargetNetworkForget = 410;  // + slot (asks first)
inline constexpr int kTargetScreen = 420;          // how Pip is held (plan §3.16)
inline constexpr int kTargetScreenPortrait = 421;
inline constexpr int kTargetScreenLandscape = 422;
inline constexpr int kTargetScreenTurn = 423;
inline constexpr int kTargetScreenBack = 424;
inline constexpr int kTargetVoicePage = 425;    // the voice line: opens the Voice notes page (plan §4.1)
inline constexpr int kTargetKeepAlways = 426;   // keep recordings whose text was used: always,
inline constexpr int kTargetKeep30 = 427;       // 30 days,
inline constexpr int kTargetKeep7 = 428;        // or 7 days after
inline constexpr int kTargetVoicePageBack = 429;
inline constexpr int kTargetScreenOutfits = 430;  // holiday outfits on or off (plan §3.11)
// The list's rows open their pages: Wi-Fi is kTargetNetworks, Screen
// kTargetScreen and Voice notes kTargetVoicePage (above).
inline constexpr int kTargetClockPage = 431;
inline constexpr int kTargetClockBack = 432;
inline constexpr int kTargetPhonePage = 433;
inline constexpr int kTargetPhoneOpen = 434;  // start the phone page (kTargetPhoneStop stops it)
inline constexpr int kTargetPhoneBack = 435;
inline constexpr int kTargetAboutPage = 436;
inline constexpr int kTargetAboutBack = 437;

enum class SettingsPage : uint8_t { List, Wifi, Clock, Screen, Voice, Phone, About };

// What the About page shows that only the device knows; main sets it.
struct AboutInfo {
    const char *firmware = "";  // the running build's version (static storage)
    int millivolts = 0;         // the battery's; 0 when unknown
    bool usb = false;           // USB power is in
    bool card = false;          // a microSD card is mounted
};

struct SettingsView {
    const NetView *net = nullptr;
    SettingsPage page = SettingsPage::List;
    bool clock_known = false;    // the wall clock came from the RTC or a sync
    // Asking before forgetting: a slot, net::kMaxNetworks for everything, -1 for nothing.
    int confirm_forget = -1;
    bool starting_setup = false;  // asked for the hotspot; it isn't up yet
    state::Zone zone;             // for showing times
    bool twelve_hour = false;
    const char *zone_text = "";   // "America/New_York", or where the offset comes from
    const char *zone_short = "";  // the same, short, for the list's Clock row
    PortalView portal;            // the phone page
    bool portrait = false;        // how Pip is held now
    bool turned = false;
    bool outfits = true;          // Pip dresses up around holidays and birthdays
    int keep_days = 0;            // recordings whose text was used are kept this long; 0 for always
    int usage_minutes = -1;       // transcribed this month; -1 when the clock is unknown
    // About
    AboutInfo about;
    int battery_percent = -1;     // -1 when unknown
    const char *pet_name = "Pip";
    int64_t hatched_at = 0;       // epoch seconds; 0 when unknown
    int64_t now = 0;              // epoch seconds; 0 when the clock is unknown
};

void draw_settings_content(gfx::Canvas &canvas, const SettingsView &view, HitList &targets);

// Shown while the setup hotspot runs: its name, passphrase and PIN.
void draw_setup_content(gfx::Canvas &canvas, const NetView &net, HitList &targets);

}  // namespace pip::ui
