#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/net/listen.h"
#include "pip/net/status.h"
#include "pip/net/survey.h"
#include "pip/ui/hit.h"

namespace pip::ui {

inline constexpr int kTargetWifiNearby = 900;  // the two views
inline constexpr int kTargetWifiConnection = 901;
inline constexpr int kTargetWifiScan = 902;
inline constexpr int kTargetWifiCheck = 903;
inline constexpr int kTargetWifiUp = 904;
inline constexpr int kTargetWifiDown = 905;
inline constexpr int kTargetWifiListen = 906;       // the third view
inline constexpr int kTargetWifiListenStart = 907;  // Listen, or Listen again
inline constexpr int kTargetWifiListenStop = 908;
inline constexpr int kTargetWifiAllChannels = 909;  // hop again after staying on one channel
inline constexpr int kTargetWifiChannel = 910;      // + the channel (1 to 11): stay on it; ... 921
inline constexpr int kTargetWifiCapture = 922;       // start or stop PCAP capture to the card
inline constexpr int kTargetWifiCaptureFilter = 923; // cycle the filter (all / management)
inline constexpr int kTargetWifiCaptureNet = 924;    // + a notable row (0 to 5): capture just that network; ... 929

inline constexpr int kWifiRowsPerPage = 5;  // in landscape; portrait fits more (wifi_rows_for())

struct WifiView {
    bool connection = false;               // the check, rather than the nearby list
    bool listen = false;                   // listening, rather than either
    const net::Listening *listening = nullptr;
    net::CaptureFilter capture_filter = net::CaptureFilter::All;  // the filter chosen for the next capture
    const net::Survey *survey = nullptr;   // revision 0: no scan yet
    const bool *is_new = nullptr;          // per survey entry: new to Pip
    const net::Status *net = nullptr;      // saved networks, what the radio is doing
    int new_count = 0;
    int64_t surveyed_at = 0;               // epoch seconds of the survey shown; 0 when unknown
    int64_t now = 0;
    const net::Diagnosis *diagnosis = nullptr;
    int page = 0;
    int rows_per_page = kWifiRowsPerPage;  // wifi_rows_for() the canvas it goes on
};

// How many networks a page of the list holds on this canvas.
int wifi_rows_for(const gfx::Canvas &canvas);
int wifi_pages(const WifiView &view);
// The Wi-Fi tool (plan §4.3): nearby networks from a scan of every channel,
// the connection check's steps with the signal over a minute, and listening:
// each channel's frames a second, and the networks with deauth, disassoc or
// EAPOL frames.
void draw_wifi_content(gfx::Canvas &canvas, const WifiView &view, HitList &targets);

}  // namespace pip::ui
