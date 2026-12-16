#include "pip/social/ble.h"

#include <cstring>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "pip/social/stage1.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

namespace pip::social::ble {
namespace {

constexpr char kTag[] = "social";
constexpr size_t kMaxSightings = 64;
constexpr size_t kMaxGreetings = 16;
constexpr int32_t kConnectTimeoutMs = 3000;   // to reach a Pip that was heard
constexpr uint64_t kGreetTimeoutUs = 8000000;  // the whole hello with one Pip

// Pip's 128-bit UUIDs (service, profile, hello) are in pip/social/stage1.h,
// which the advertisement's service data uses too.

SemaphoreHandle_t s_synced = nullptr;
uint8_t s_own_addr_type = BLE_OWN_ADDR_PUBLIC;
bool s_ready = false;
char s_name[24] = "Pip";

uint8_t s_profile[kProfileBytes];  // the advertised bytes
Profile s_identity;                // current identity + mood/flags
uint64_t s_self_id = 0;            // to filter our own reports out of a scan
volatile bool s_want_advertising = false;

ble_uuid128_t s_service_uuid;
ble_uuid128_t s_profile_uuid;
ble_uuid128_t s_hello_uuid;
ble_gatt_chr_def s_chars[3];
ble_gatt_svc_def s_services[2];

// Scan state and the sightings gathered in the current window.
portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
volatile bool s_scanning = false;
esp_timer_handle_t s_scan_timer = nullptr;
struct Slot {
    uint64_t pip_id;
    int8_t rssi;
    char name[24];
    ble_addr_t addr;  // for saying hello; never leaves this file
    bool open_to_meet;
    bool mutual;
};
Slot s_sightings[kMaxSightings];
uint32_t s_sighting_count = 0;

// Saying hello after a look-around (all on the NimBLE host task, except the
// timeout, which only cancels or terminates).
volatile bool s_greeting = false;
int s_greet_slot = -1;  // the sighting being greeted
int s_greets_tried = 0;
uint16_t s_greet_conn = BLE_HS_CONN_HANDLE_NONE;
uint16_t s_greet_start = 0;  // the Pip service's handle range on the peer
uint16_t s_greet_end = 0;
uint16_t s_hello_handle = 0;
esp_timer_handle_t s_greet_timer = nullptr;

// Hellos received, waiting for main.
Greeting s_greetings[kMaxGreetings];
uint32_t s_greeting_count = 0;

void rebuild_profile()
{
    build_profile(s_identity, s_profile);
}

void start_advertising();

int on_gap_event(ble_gap_event *event, void *)
{
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
        const ble_gap_disc_desc &report = event->disc;
        Profile peer;
        if (!parse_advert(report.data, report.length_data, peer) || peer.pip_id == s_self_id) {
            break;
        }
        char name[24];
        advert_name(report.data, report.length_data, name, sizeof(name));
        portENTER_CRITICAL(&s_lock);
        bool found = false;
        for (uint32_t i = 0; i < s_sighting_count; ++i) {
            if (s_sightings[i].pip_id == peer.pip_id) {
                if (report.rssi > s_sightings[i].rssi) {
                    s_sightings[i].rssi = report.rssi;
                }
                if (name[0] != '\0') {
                    std::strncpy(s_sightings[i].name, name, sizeof(s_sightings[i].name) - 1);
                }
                found = true;
                break;
            }
        }
        if (!found && s_sighting_count < kMaxSightings) {
            Slot &slot = s_sightings[s_sighting_count++];
            slot.pip_id = peer.pip_id;
            slot.rssi = report.rssi;
            std::memset(slot.name, 0, sizeof(slot.name));
            std::strncpy(slot.name, name, sizeof(slot.name) - 1);
            slot.addr = report.addr;
            slot.open_to_meet = (peer.flags & kFlagOpenToMeet) != 0;
            slot.mutual = false;
        }
        portEXIT_CRITICAL(&s_lock);
        break;
    }
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0 && s_want_advertising) {
            start_advertising();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (s_want_advertising) {
            start_advertising();
        }
        break;
    default:
        break;
    }
    return 0;
}

int on_profile_access(uint16_t, uint16_t, ble_gatt_access_ctxt *context, void *)
{
    if (context->op != BLE_GATT_ACCESS_OP_READ_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    return os_mbuf_append(context->om, s_profile, sizeof(s_profile)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

// Another Pip writes its profile here to say hello. Accepted only while this
// Pip is discoverable, as the meeting is mutual only when both opted in.
int on_hello_access(uint16_t conn_handle, uint16_t, ble_gatt_access_ctxt *context, void *)
{
    if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    if (!s_want_advertising) {
        return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    }
    uint8_t data[kProfileBytes];
    uint16_t length = 0;
    if (OS_MBUF_PKTLEN(context->om) != kProfileBytes ||
        ble_hs_mbuf_to_flat(context->om, data, sizeof(data), &length) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    Profile peer;
    if (!parse_profile(data, length, peer) || peer.pip_id == s_self_id || peer.pip_id == 0) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    int8_t rssi = -128;
    ble_gap_conn_rssi(conn_handle, &rssi);
    portENTER_CRITICAL(&s_lock);
    bool known = false;
    for (uint32_t i = 0; i < s_greeting_count; ++i) {
        known = known || s_greetings[i].pip_id == peer.pip_id;
    }
    if (!known && s_greeting_count < kMaxGreetings) {
        s_greetings[s_greeting_count].pip_id = peer.pip_id;
        s_greetings[s_greeting_count].rssi = rssi;
        ++s_greeting_count;
    }
    portEXIT_CRITICAL(&s_lock);
    return 0;
}

void greet_next();

void greet_finish_peer()
{
    if (s_greet_timer != nullptr) {
        esp_timer_stop(s_greet_timer);
    }
    s_greet_conn = BLE_HS_CONN_HANDLE_NONE;
    greet_next();
}

int on_hello_written(uint16_t conn_handle, const ble_gatt_error *error, ble_gatt_attr *, void *)
{
    if (error->status == 0) {
        portENTER_CRITICAL(&s_lock);
        if (s_greet_slot >= 0 && static_cast<uint32_t>(s_greet_slot) < s_sighting_count) {
            s_sightings[s_greet_slot].mutual = true;
        }
        portEXIT_CRITICAL(&s_lock);
    }
    ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
}

int on_hello_found(uint16_t conn_handle, const ble_gatt_error *error, const ble_gatt_chr *chr, void *)
{
    if (error->status == 0 && chr != nullptr) {
        s_hello_handle = chr->val_handle;
        return 0;
    }
    uint8_t own[kProfileBytes];
    std::memcpy(own, s_profile, sizeof(own));
    if (error->status != BLE_HS_EDONE || s_hello_handle == 0 ||
        ble_gattc_write_flat(conn_handle, s_hello_handle, own, sizeof(own), on_hello_written, nullptr) != 0) {
        ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

int on_service_found(uint16_t conn_handle, const ble_gatt_error *error, const ble_gatt_svc *service, void *)
{
    if (error->status == 0 && service != nullptr) {
        s_greet_start = service->start_handle;
        s_greet_end = service->end_handle;
        return 0;
    }
    if (error->status != BLE_HS_EDONE || s_greet_start == 0 ||
        ble_gattc_disc_chrs_by_uuid(conn_handle, s_greet_start, s_greet_end, &s_hello_uuid.u, on_hello_found,
                                    nullptr) != 0) {
        ble_gap_terminate(conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    return 0;
}

int on_greet_event(ble_gap_event *event, void *)
{
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status != 0) {
            greet_finish_peer();
            break;
        }
        s_greet_conn = event->connect.conn_handle;
        s_greet_start = s_greet_end = s_hello_handle = 0;
        if (ble_gattc_disc_svc_by_uuid(s_greet_conn, &s_service_uuid.u, on_service_found, nullptr) != 0) {
            ble_gap_terminate(s_greet_conn, BLE_ERR_REM_USER_CONN_TERM);
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        greet_finish_peer();
        break;
    default:
        break;
    }
    return 0;
}

// The next Pip to say hello to, or the end of the greeting.
void greet_next()
{
    while (s_greeting) {
        ++s_greet_slot;
        portENTER_CRITICAL(&s_lock);
        const bool more = static_cast<uint32_t>(s_greet_slot) < s_sighting_count && s_greets_tried < kMaxGreets;
        const Slot slot = more ? s_sightings[s_greet_slot] : Slot{};
        portEXIT_CRITICAL(&s_lock);
        if (!more || !s_want_advertising) {
            s_greeting = false;
            if (s_want_advertising && !ble_gap_adv_active()) {
                start_advertising();
            }
            return;
        }
        if (!slot.open_to_meet) {
            continue;
        }
        ++s_greets_tried;
        if (s_greet_timer != nullptr) {
            esp_timer_start_once(s_greet_timer, kGreetTimeoutUs);
        }
        const int result =
            ble_gap_connect(s_own_addr_type, &slot.addr, kConnectTimeoutMs, nullptr, on_greet_event, nullptr);
        if (result == 0) {
            return;  // on_greet_event carries on
        }
        ESP_LOGW(kTag, "hello: couldn't connect (%d)", result);
        if (s_greet_timer != nullptr) {
            esp_timer_stop(s_greet_timer);
        }
    }
}

// A hello that hangs: give up on that Pip (the disconnect moves on).
void greet_timer_fired(void *)
{
    if (s_greet_conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_greet_conn, BLE_ERR_REM_USER_CONN_TERM);
    } else if (ble_gap_conn_active()) {
        ble_gap_conn_cancel();  // its CONNECT event (cancelled) moves on
    }
}

void start_advertising()
{
    // NimBLE won't change the advertisement data while advertising is live, so
    // stop first. This matters when the identity or mood changes mid-session
    // (set_identity / set_profile): without the stop, the old payload keeps
    // going out. ble_gap_adv_stop() doesn't fire the GAP callback, so there's
    // no re-entry here.
    if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
    uint8_t adv[31];
    const size_t adv_len = build_adv_data(s_identity, adv);
    uint8_t rsp[31];
    const size_t rsp_len = build_scan_response(s_name, rsp);
    ble_gap_adv_set_data(adv, adv_len);
    ble_gap_adv_rsp_set_data(rsp, rsp_len);
    ble_gap_adv_params params = {};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    params.itvl_min = BLE_GAP_ADV_ITVL_MS(200);
    params.itvl_max = BLE_GAP_ADV_ITVL_MS(200);
    const int result = ble_gap_adv_start(s_own_addr_type, nullptr, BLE_HS_FOREVER, &params, on_gap_event, nullptr);
    if (result != 0 && result != BLE_HS_EALREADY) {
        ESP_LOGW(kTag, "advertising did not start (%d)", result);
    }
}

void scan_timer_fired(void *)
{
    stop_scan();
}

void on_sync()
{
    ble_addr_t address;
    if (ble_hs_id_gen_rnd(0, &address) == 0 && ble_hs_id_set_rnd(address.val) == 0) {
        s_own_addr_type = BLE_OWN_ADDR_RANDOM;  // random static: a new MAC each boot
    } else {
        ble_hs_id_infer_auto(0, &s_own_addr_type);
    }
    xSemaphoreGive(s_synced);
}

void on_reset(int reason)
{
    ESP_LOGW(kTag, "BLE host reset (reason %d)", reason);
}

void host_task(void *)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

}  // namespace

bool start(const Config &config)
{
    if (s_ready) {
        return true;
    }
    s_identity.version = kStage1Version;
    s_identity.pip_id = config.pip_id;
    s_identity.appearance_seed = config.appearance_seed;
    s_identity.mood = config.mood;
    s_identity.flags = config.flags;
    s_self_id = config.pip_id;
    if (config.name != nullptr) {
        std::strncpy(s_name, config.name, sizeof(s_name) - 1);
        s_name[sizeof(s_name) - 1] = '\0';
    }
    rebuild_profile();

    if (nimble_port_init() != ESP_OK) {
        ESP_LOGE(kTag, "NimBLE did not init");
        return false;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_svc_gap_init();
    ble_svc_gatt_init();

    s_service_uuid.u.type = BLE_UUID_TYPE_128;
    std::memcpy(s_service_uuid.value, kServiceUuid, sizeof(kServiceUuid));
    s_profile_uuid.u.type = BLE_UUID_TYPE_128;
    std::memcpy(s_profile_uuid.value, kProfileUuid, sizeof(kProfileUuid));
    s_hello_uuid.u.type = BLE_UUID_TYPE_128;
    std::memcpy(s_hello_uuid.value, kHelloUuid, sizeof(kHelloUuid));
    s_chars[0].uuid = &s_profile_uuid.u;
    s_chars[0].access_cb = on_profile_access;
    s_chars[0].flags = BLE_GATT_CHR_F_READ;
    s_chars[1].uuid = &s_hello_uuid.u;
    s_chars[1].access_cb = on_hello_access;
    s_chars[1].flags = BLE_GATT_CHR_F_WRITE;
    s_services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
    s_services[0].uuid = &s_service_uuid.u;
    s_services[0].characteristics = s_chars;
    if (ble_gatts_count_cfg(s_services) != 0 || ble_gatts_add_svcs(s_services) != 0) {
        ESP_LOGE(kTag, "GATT registration failed");
        return false;
    }
    ble_svc_gap_device_name_set(s_name);

    const esp_timer_create_args_t timer_args = {
        .callback = scan_timer_fired,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "pip_scan",
        .skip_unhandled_events = true,
    };
    esp_timer_create(&timer_args, &s_scan_timer);
    const esp_timer_create_args_t greet_args = {
        .callback = greet_timer_fired,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "pip_greet",
        .skip_unhandled_events = true,
    };
    esp_timer_create(&greet_args, &s_greet_timer);

    s_synced = xSemaphoreCreateBinary();
    nimble_port_freertos_init(host_task);
    if (xSemaphoreTake(s_synced, pdMS_TO_TICKS(5000)) != pdTRUE) {
        ESP_LOGE(kTag, "BLE host did not sync");
        return false;
    }
    s_ready = true;
    return true;
}

bool ready()
{
    return s_ready;
}

void set_profile(uint8_t mood, uint8_t flags)
{
    s_identity.mood = mood;
    s_identity.flags = flags;
    rebuild_profile();
    if (s_ready && s_want_advertising && ble_gap_adv_active()) {
        start_advertising();
    }
}

void set_discoverable(bool on, uint8_t mood, uint8_t flags)
{
    if (!s_ready) {
        return;
    }
    s_identity.mood = mood;
    s_identity.flags = flags;
    rebuild_profile();
    s_want_advertising = on;
    if (on) {
        start_advertising();
    } else if (ble_gap_adv_active()) {
        ble_gap_adv_stop();
    }
}

bool discoverable()
{
    return s_want_advertising;
}

void set_identity(uint64_t pip_id, uint16_t appearance_seed)
{
    s_identity.pip_id = pip_id;
    s_identity.appearance_seed = appearance_seed;
    s_self_id = pip_id;
    rebuild_profile();
    if (s_ready && s_want_advertising && ble_gap_adv_active()) {
        start_advertising();
    }
}

void start_scan(uint32_t window_ms)
{
    if (!s_ready) {
        return;
    }
    portENTER_CRITICAL(&s_lock);
    s_sighting_count = 0;
    portEXIT_CRITICAL(&s_lock);
    if (ble_gap_disc_active()) {
        ble_gap_disc_cancel();
    }
    ble_gap_disc_params params = {};
    params.passive = 1;  // never transmit a scan request
    params.itvl = BLE_GAP_SCAN_ITVL_MS(100);
    params.window = BLE_GAP_SCAN_WIN_MS(30);  // 30% duty
    params.filter_duplicates = 0;
    const int result = ble_gap_disc(s_own_addr_type, BLE_HS_FOREVER, &params, on_gap_event, nullptr);
    if (result != 0) {
        ESP_LOGW(kTag, "scan did not start (%d)", result);
        return;
    }
    s_scanning = true;
    if (s_scan_timer != nullptr && window_ms > 0) {
        esp_timer_stop(s_scan_timer);
        esp_timer_start_once(s_scan_timer, static_cast<uint64_t>(window_ms) * 1000);
    }
}

void stop_scan()
{
    if (s_scan_timer != nullptr) {
        esp_timer_stop(s_scan_timer);
    }
    if (ble_gap_disc_active()) {
        ble_gap_disc_cancel();
    }
    s_scanning = false;
}

bool scanning()
{
    return s_scanning;
}

uint32_t heard_count()
{
    portENTER_CRITICAL(&s_lock);
    const uint32_t n = s_sighting_count;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

size_t take_sightings(Sighting *out, size_t max)
{
    portENTER_CRITICAL(&s_lock);
    size_t n = s_sighting_count < max ? s_sighting_count : max;
    for (size_t i = 0; i < n; ++i) {
        out[i].pip_id = s_sightings[i].pip_id;
        out[i].rssi = s_sightings[i].rssi;
        std::memcpy(out[i].name, s_sightings[i].name, sizeof(out[i].name));
        out[i].mutual = s_sightings[i].mutual;
    }
    s_sighting_count = 0;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

void start_greeting()
{
    if (!s_ready || s_greeting || !s_want_advertising) {
        return;
    }
    s_greet_slot = -1;
    s_greets_tried = 0;
    s_greeting = true;
    // Connections are made from the host task's callbacks; this kicks off the
    // first one from here. NimBLE's GAP calls take the host lock.
    greet_next();
}

bool greeting()
{
    return s_greeting;
}

size_t take_greetings(Greeting *out, size_t max)
{
    portENTER_CRITICAL(&s_lock);
    const size_t n = s_greeting_count < max ? s_greeting_count : max;
    for (size_t i = 0; i < n; ++i) {
        out[i] = s_greetings[i];
    }
    s_greeting_count = 0;
    portEXIT_CRITICAL(&s_lock);
    return n;
}

}  // namespace pip::social::ble
