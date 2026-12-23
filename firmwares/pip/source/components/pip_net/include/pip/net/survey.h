#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The Wi-Fi tool's survey and connection check (docs/ARCHITECTURE_PLAN.md
// §4.3), as plain data with no ESP-IDF dependency, so the UI and the host
// tests use it as is. Network names and addresses appear on Pip's own screen
// only: never in logs, backups or the phone page.
namespace pip::net {

enum class Security : uint8_t { Open, Wep, Wpa, Wpa2, Wpa3, Wpa2Wpa3, Enterprise, Other };
const char *security_name(Security security);  // "open", "WPA2", ...

struct Network {
    char ssid[33] = "";  // "" for a hidden network
    uint8_t bssid[6] = {};
    uint8_t channel = 0;
    int8_t rssi = 0;  // dBm
    Security security = Security::Other;
};

// One scan of every channel, strongest first.
inline constexpr int kSurveyMax = 32;
struct Survey {
    uint32_t revision = 0;  // changes with every scan
    bool ok = false;        // the scan ran
    int found = 0;          // networks heard, which can be more than kept
    int count = 0;          // kept in `networks`
    Network networks[kSurveyMax];
};

// 0-4 bars, and a word, for a signal strength in dBm.
int signal_bars(int rssi);
const char *signal_word(int rssi);

// The networks Pip has met, remembered as salted 32-bit hashes of their
// BSSIDs: enough to tell a new network from a known one, with no list of
// names or addresses kept. The oldest are forgotten past kMax.
class Seen {
public:
    static constexpr size_t kMax = 512;

    explicit Seen(uint32_t salt = 0) : salt_(salt) {}
    // True when the network is new to Pip; it's remembered from then on.
    bool meet(const uint8_t bssid[6]);
    bool known(const uint8_t bssid[6]) const;
    uint32_t salt() const { return salt_; }
    uint32_t total() const { return total_; }  // every network ever met, forgotten ones included

    std::string to_json() const;
    bool from_json(const std::string &json);

private:
    uint32_t hash(const uint8_t bssid[6]) const;

    uint32_t salt_ = 0;
    uint32_t total_ = 0;
    std::vector<uint32_t> hashes_;  // oldest first
};

// The connection check: each step's outcome, filled in as it runs.
enum class Step : uint8_t { Join, Address, Names, Router, Internet, SignIn, Count };
enum class Outcome : uint8_t { Waiting, Running, Passed, Warning, Failed, Skipped };
const char *step_name(Step step);  // "Join", "Address", ...

struct Diagnosis {
    static constexpr int kSteps = static_cast<int>(Step::Count);
    static constexpr int kSignalSamples = 30;  // one every 2 s after the steps

    uint32_t revision = 0;
    bool running = false;
    Outcome outcomes[kSteps] = {};
    char details[kSteps][96] = {};
    int8_t signal[kSignalSamples] = {};  // dBm
    int signal_count = 0;
};

}  // namespace pip::net
