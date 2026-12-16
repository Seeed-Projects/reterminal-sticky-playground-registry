#include "pip/focus/timer.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "cJSON.h"

namespace pip::focus {
namespace {

constexpr uint32_t kPresets[] = {1, 5, 10, 15, 20, 25, 30, 40, 45, 50, 60, 75, 90};
constexpr int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);
constexpr int kVersion = 1;

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

bool read_whole(const cJSON *object, const char *key, double high, double &out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(item) || item->valuedouble < 0 || item->valuedouble > high ||
        item->valuedouble != std::floor(item->valuedouble)) {
        return false;
    }
    out = item->valuedouble;
    return true;
}

}  // namespace

void Timer::adjust_minutes(int step)
{
    if (phase_ != Phase::Idle) {
        return;
    }
    int index = 0;
    while (index < kPresetCount - 1 && kPresets[index] < work_minutes_) {
        ++index;
    }
    index = std::clamp(index + step, 0, kPresetCount - 1);
    work_minutes_ = kPresets[index];
}

void Timer::start_work(int64_t now)
{
    phase_ = Phase::Work;
    paused_ = false;
    session_minutes_ = work_minutes_;
    ends_at_ = now + static_cast<int64_t>(work_minutes_) * 60;
}

void Timer::start_break(int64_t now)
{
    phase_ = Phase::Break;
    paused_ = false;
    ends_at_ = now + static_cast<int64_t>(kBreakMinutes) * 60;
}

void Timer::pause(int64_t now)
{
    if (counting()) {
        remaining_at_pause_ = remaining_s(now);
        paused_ = true;
    }
}

void Timer::resume(int64_t now)
{
    if (active() && paused_) {
        ends_at_ = now + remaining_at_pause_;
        paused_ = false;
    }
}

void Timer::stop()
{
    phase_ = Phase::Idle;
    paused_ = false;
}

void Timer::finish()
{
    if (phase_ == Phase::Done) {
        phase_ = Phase::Idle;
    }
}

Event Timer::update(int64_t now)
{
    if (!counting() || now < ends_at_) {
        return Event::None;
    }
    if (phase_ == Phase::Work) {
        phase_ = Phase::Done;
        return Event::WorkFinished;
    }
    phase_ = Phase::Idle;
    return Event::BreakFinished;
}

uint32_t Timer::remaining_s(int64_t now) const
{
    if (!active()) {
        return 0;
    }
    if (paused_) {
        return remaining_at_pause_;
    }
    return now >= ends_at_ ? 0 : static_cast<uint32_t>(ends_at_ - now);
}

uint32_t Timer::minutes_shown(int64_t now) const
{
    return (remaining_s(now) + 59) / 60;
}

int64_t Timer::next_change(int64_t now) const
{
    if (!counting()) {
        return 0;
    }
    const uint32_t remaining = remaining_s(now);
    if (remaining == 0) {
        return now;
    }
    // The shown minutes drop when the remainder crosses a whole minute.
    const uint32_t into_minute = remaining % 60;
    return now + (into_minute == 0 ? 60 : into_minute);
}

std::string Timer::to_json(uint32_t seq) const
{
    JsonPtr root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddNumberToObject(root.get(), "v", kVersion);
    cJSON_AddNumberToObject(root.get(), "seq", seq);
    cJSON_AddNumberToObject(root.get(), "phase", static_cast<int>(phase_));
    cJSON_AddBoolToObject(root.get(), "paused", paused_);
    cJSON_AddNumberToObject(root.get(), "ends_at", static_cast<double>(ends_at_));
    cJSON_AddNumberToObject(root.get(), "remaining_at_pause", remaining_at_pause_);
    cJSON_AddNumberToObject(root.get(), "work_minutes", work_minutes_);
    cJSON_AddNumberToObject(root.get(), "session_minutes", session_minutes_);
    char *text = cJSON_PrintUnformatted(root.get());
    std::string json = text != nullptr ? text : "";
    cJSON_free(text);
    return json;
}

bool Timer::from_json(const std::string &json, uint32_t &seq)
{
    if (json.empty()) {
        return false;
    }
    JsonPtr root(cJSON_ParseWithLength(json.data(), json.size()), cJSON_Delete);
    if (!cJSON_IsObject(root.get())) {
        return false;
    }
    double version = 0;
    double seq_value = 0;
    double phase = 0;
    double ends_at = 0;
    double remaining = 0;
    double work = 0;
    double session = 0;
    const cJSON *paused = cJSON_GetObjectItemCaseSensitive(root.get(), "paused");
    if (!read_whole(root.get(), "v", 1000, version) || version != kVersion ||
        !read_whole(root.get(), "seq", 4294967295.0, seq_value) || !read_whole(root.get(), "phase", 3, phase) ||
        !read_whole(root.get(), "ends_at", 9007199254740991.0, ends_at) ||
        !read_whole(root.get(), "remaining_at_pause", 90 * 60, remaining) ||
        !read_whole(root.get(), "work_minutes", 90, work) || work < 1 ||
        !read_whole(root.get(), "session_minutes", 90, session) || !cJSON_IsBool(paused)) {
        return false;
    }
    phase_ = static_cast<Phase>(static_cast<int>(phase));
    paused_ = cJSON_IsTrue(paused);
    ends_at_ = static_cast<int64_t>(ends_at);
    remaining_at_pause_ = static_cast<uint32_t>(remaining);
    work_minutes_ = static_cast<uint32_t>(work);
    session_minutes_ = static_cast<uint32_t>(session);
    seq = static_cast<uint32_t>(seq_value);
    return true;
}

int load_newest(const std::vector<std::string> &copies, Timer &timer, uint32_t &seq)
{
    int best = -1;
    uint32_t best_seq = 0;
    Timer best_timer;
    for (size_t i = 0; i < copies.size(); ++i) {
        Timer candidate;
        uint32_t candidate_seq = 0;
        if (candidate.from_json(copies[i], candidate_seq) && (best < 0 || candidate_seq > best_seq)) {
            best = static_cast<int>(i);
            best_seq = candidate_seq;
            best_timer = candidate;
        }
    }
    if (best >= 0) {
        timer = best_timer;
        seq = best_seq;
    }
    return best;
}

}  // namespace pip::focus
