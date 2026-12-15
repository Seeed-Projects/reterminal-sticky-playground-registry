// Phase 1: input, display task, storage, Pip's personality and the Focus
// timer driving the app shell (docs/PHASE1_LOG.md, increments 2-5).
// Phase 3: Wi-Fi setup and the clock over SNTP, notes and lists with the phone
// page, Environment (indoor sensor and weather), local time and the indoor
// history from timer wakes, Sudoku, backup and firmware upload, the Wi-Fi
// tool, voice notes, and the Journal's timeline (docs/PHASE3_LOG.md).
// Phase 4: the Reader (reader.cpp; docs/PHASE4_LOG.md).
// The rest of the application layer is split by area; app.h lists it.
#include "app.h"

using namespace app;

extern "C" void app_main()
{
    uint8_t wake_buttons = 0;
    bsp::WakeReason wake = bsp::wake_reason(wake_buttons);
    const bool kept = sleep_state_kept();
    if (wake == bsp::WakeReason::Timer && kept && s_sleep.timer_kind != kTimerFull) {
        if (s_sleep.timer_kind == kTimerPicture) {
            picture_wake();  // sleeps again, unless Pip should wake properly
        } else {
            history_wake();
        }
        wake = bsp::WakeReason::Button;  // someone pressed a button, or the clock failed
        s_wall_valid = false;            // read again below, after the board is up
    }
    if (!kept) {
        // Reloaded from the image: start the picture's time and the battery count afresh.
        std::memset(&s_sleep.picture, 0, sizeof(s_sleep.picture));
        std::memset(&s_sleep.power, 0, sizeof(s_sleep.power));
        s_sleep.power.remaining = -1;
        s_sleep.flags = 0;
    }
    ESP_ERROR_CHECK(bsp::board_init());
    ESP_LOGI(kTag, "boot: %s wake%s", bsp::wake_reason_name(wake),
             wake == bsp::WakeReason::Button ? (wake_buttons & bsp::kButtonOk     ? " (OK)"
                                                : wake_buttons & bsp::kButtonUp   ? " (Up)"
                                                : wake_buttons & bsp::kButtonDown ? " (Down)"
                                                                                  : "")
                                             : "");
    pip::update::log_boot_slot();
#ifdef PIP_ROLLBACK_TEST
    // Rollback test build: fail before confirming this image, so the
    // bootloader has to return to the previous one.
    ESP_LOGE(kTag, "ROLLBACK TEST BUILD: failing on purpose before confirming this image");
    abort();
#endif
    read_wall_clock();

    static pip::pet::Engine engine(s_pet);
    s_book_lock = xSemaphoreCreateMutex();
    s_voice_lock = xSemaphoreCreateMutex();
    s_unnamed = esp_random() % 1000000;
    const bool storage_ok = pip::storage::mount_userdata() == ESP_OK;
    if (kept) {
        s_history_unsaved = true;  // RTC memory has the newest copy; the next sleep saves it
    } else if (storage_ok) {
        load_history();
    } else {
        pip::env::clear(s_sleep.history);
    }
    if (storage_ok) {
        load_pet();
        load_focus();
        load_notes();
        load_sudoku();
        load_life();
        load_voice_settings();
        load_seen();
        s_journal_ok = true;
        load_journal();
        load_social();
        load_encounters();
    } else {
        new_identity();  // an ephemeral BLE identity this session
        ESP_LOGE(kTag, "userdata unavailable; Pip's state will not persist this session");
    }
    engine.wake(wall_now(), esp_random());
    ESP_LOGI(kTag, "Pip is %s (seed %" PRIu32 "), cheer %d, energy %d: \"%s\"", pip::pet::trait_name(engine.trait()),
             s_pet.seed, s_pet.cheer, s_pet.energy, engine.line());
    engine.take_changed();
    bool boot_saved = false;
    if (storage_ok) {
        boot_saved = save_pet("boot");
    }
#ifdef PIP_DISCHARGE_TEST
    discharge_test(boot_saved);
#else
    (void)boot_saved;
#endif
#ifdef PIP_STORAGE_STRESS
    if (storage_ok) {
        storage_stress();
    }
#endif

    ESP_ERROR_CHECK(bsp::display_init());

    // Updates from the SD card, while nothing else uses the shared SPI bus.
    // Timer wakes skip this so the chime isn't delayed.
    if (wake != bsp::WakeReason::Timer) {
        const int64_t check_start = esp_timer_get_time();
        const pip::update::Result update = pip::update::install_from_sd(show_updating);
        bsp::sd_unmount();
        ESP_LOGI(kTag, "SD update check: %s (%" PRId64 " ms)", pip::update::result_name(update),
                 (esp_timer_get_time() - check_start) / 1000);
        if (update == pip::update::Result::Installed) {
            ESP_LOGI(kTag, "restarting into the new firmware");
            vTaskDelay(pdMS_TO_TICKS(200));
            esp_restart();
        }
    }

    ESP_ERROR_CHECK(bsp::buttons_init());
    const bool has_touch = bsp::touch_init() == ESP_OK;
    if (!has_touch) {
        ESP_LOGW(kTag, "touch unavailable; buttons only");
    }
    if (bsp::fuel_gauge_init(bsp::sensor_bus()) != ESP_OK) {
        ESP_LOGW(kTag, "fuel gauge unavailable");
    }
    if (kept) {
        log_sleep_power(storage_ok);
    }
#ifdef PIP_PICTURE_TEST
    if (storage_ok) {
        const std::vector<std::string> kept_lines = pip::storage::read_copies(kPowerRecord);
        ESP_LOGI(kTag, "PICTURE TEST BUILD: the last summary kept: %s",
                 kept_lines.empty() || kept_lines[0].empty() ? "none" : kept_lines[0].c_str());
    }
#endif
    if (bsp::buzzer_init() != ESP_OK) {
        ESP_LOGW(kTag, "buzzer unavailable");
    }
    if (bsp::sht40_init(bsp::sensor_bus()) != ESP_OK) {
        ESP_LOGW(kTag, "SHT40 unavailable");
    }
    if (pip::net::start() != ESP_OK) {
        ESP_LOGE(kTag, "network service has no storage; Wi-Fi setup is unavailable");
    }
    pip::net::PageHooks hooks;
    hooks.read = web_read_notes;
    hooks.edit = web_edit_notes;
    hooks.backup = web_backup;
    hooks.restore = web_restore;
    hooks.voice_list = web_voice_list;
    hooks.voice_path = web_voice_path;
    hooks.voice_delete = web_voice_delete;
    hooks.voice_note = voice_to_note;
    hooks.voice_add = web_voice_add;
    hooks.books_list = pip::reader::web_books;
    hooks.book_upload = pip::reader::web_book_upload;
    hooks.book_delete = pip::reader::web_book_delete;
    hooks.pictures_list = pip::pictures::web_list;
    hooks.picture_upload = pip::pictures::web_upload;
    hooks.picture_read = pip::pictures::web_read;
    hooks.picture_delete = pip::pictures::web_delete;
    hooks.picture_sleep = pip::pictures::web_sleep;
    hooks.captures_list = web_captures_list;
    hooks.capture_path = web_capture_path;
    hooks.capture_delete = web_capture_delete;
    pip::net::set_page_hooks(hooks);
    pip::net::VoiceHooks voice_hooks;
    voice_hooks.waiting = net_voice_waiting;
    voice_hooks.claim = net_voice_claim;
    voice_hooks.done = net_voice_done;
    pip::net::set_voice_hooks(voice_hooks);

    ESP_ERROR_CHECK(pip::services::display_service_start());
    s_frame = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    s_events = xQueueCreate(32, sizeof(Event));
    ESP_ERROR_CHECK(s_frame && s_events ? ESP_OK : ESP_ERR_NO_MEM);
    Canvas canvas(pip::gfx::kScreenWidth, pip::gfx::kScreenHeight, s_frame);

    static pip::ui::Shell shell(engine, s_timer);  // static: its hit list alone is 2.5 KB
    shell.attach_notes(s_book);
    shell.attach_history(s_sleep.history);
    shell.attach_sudoku(s_sudoku);
    shell.attach_life(s_life);
    shell.set_voice_settings(s_voice_settings);
    shell.attach_reader();
    pip::reader::load(shell, storage_ok);
    shell.attach_images();
    pip::pictures::init();
    shell.attach_journal(s_journal);
    shell.attach_social(s_encounters);
    shell.set_social(s_social_id, false, false, 0);
    shell.set_wall_clock(s_wall_offset, s_wall_valid);
    if (storage_ok) {
        shell.set_weather(load_weather());
    }
    // The battery, starting from the level Pip fell asleep at, so climbing back
    // out still needs its margin (plan §3.6).
    s_power = kept ? level_from_flags(s_sleep.flags) : pip::state::BatteryLevel::Unknown;
    apply_battery(shell, read_battery());
    shell.set_net(pip::net::status());
    if (storage_ok) {
        load_screen(shell);
    }
    // A timer wake may have changed the sleep picture since screen.json was saved.
    if (kept && pip::state::shows_picture(shell.screen().sleep) && s_sleep.picture.file[0] != '\0' &&
        shell.screen().picture != s_sleep.picture.file) {
        shell.set_sleep_choice(shell.screen().sleep, s_sleep.picture.file);  // saved by the main loop
    }
    const pip::gfx::Turn first_turn = shell.render(canvas);
    pip::services::display_submit(canvas.data(), RefreshHint::Page, 0, first_turn);  // the first frame is full
    if (pip::services::display_wait_idle(5000)) {
        ESP_LOGI(kTag, "first frame complete %" PRIu32 " ms after boot; main stack: %u bytes never used", now_ms(),
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
        esp_ota_mark_app_valid_cancel_rollback();  // the display works, so this image is good
    } else {
        ESP_LOGE(kTag, "first frame did not finish; leaving the image unconfirmed");
    }
    // Readings from quick wakes exist only in RTC memory until saved: save them
    // now, so a reset while awake (a crash, a reflash) can't lose them.
    if (storage_ok && kept && s_history_unsaved) {
        save_history();
    }
    // Nearly empty (plan §3.6): straight back to sleep, asking to be charged.
    // The first frame came first, so a new image still confirms itself.
    if (s_power == pip::state::BatteryLevel::Critical) {
        go_to_sleep(shell, canvas, storage_ok, "battery nearly empty");
    }
    // Voice notes: the card stays mounted while Pip is awake.
    if (pip::voice::recorder_init() != ESP_OK) {
        ESP_LOGE(kTag, "voice: the recorder didn't start");
    }
    if (ensure_card()) {
        repair_voice_notes();
    }
    refresh_voice(shell);
    expire_voice_notes(shell);  // recordings past their keeping time (plan §4.1)

#ifdef PIP_SLEEP_CYCLE_TEST
    // Sleep/wake endurance build: every boot sleeps again right after its
    // first frame and wakes on a short timer (Phase 1 exit criterion).
    ESP_LOGW(kTag, "SLEEP CYCLE TEST BUILD: boots=%" PRIu32 ", sleeping for 3 s", s_pet.boots);
    go_to_sleep(shell, canvas, storage_ok, "cycle test", 3);
#endif

    // Set the clock over Wi-Fi at most once a day, never on a timer wake (the
    // chime shouldn't wait) or below 20% on battery (on USB it always may, so
    // a clock lost to a flat battery comes back once Pip is plugged in). The
    // radio is off again after.
    const pip::net::Status net = pip::net::status();
    const int64_t since_sync = s_wall_valid && net.synced_at > 0 ? wall_now() - net.synced_at : -1;
    if (wake != bsp::WakeReason::Timer && net.wifi_saved && pip::state::background_radio_allowed(s_power, s_battery) &&
        (since_sync < 0 || since_sync >= kClockSyncEveryS)) {
        ESP_LOGI(kTag, "clock sync due; joining Wi-Fi in the background");
        pip::net::request_sync();  // it sends waiting voice notes too
    } else if (wake != bsp::WakeReason::Timer && pip::voice::waiting(list_voice_notes()) > 0) {
        request_transcription();
    }

#ifdef PIP_BLE_SMOKE
    // BLE Stage 1 bring-up smoke: advertise the Stage 1 profile and run one 10 s
    // passive scan, logging counts only. Pip keeps advertising afterwards so a
    // BLE scanner can confirm the payload.
    {
        namespace soc = pip::social;
        soc::ble::Config cfg;
        cfg.pip_id = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
        cfg.appearance_seed = static_cast<uint16_t>(esp_random());
        cfg.mood = 2;
        cfg.flags = soc::kFlagDiscoverable;
        cfg.name = "Pip";
        char label[16];
        soc::short_label(cfg.pip_id, label, sizeof(label));
        if (soc::ble::start(cfg)) {
            soc::ble::set_discoverable(true, cfg.mood, cfg.flags);
            ESP_LOGW(kTag, "BLE SMOKE: advertising as %s; internal RAM %u KB free; scanning 10 s", label,
                     static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
            soc::ble::start_scan(10000);
            vTaskDelay(pdMS_TO_TICKS(10500));
            soc::ble::Sighting heard[16];
            const size_t n = soc::ble::take_sightings(heard, 16);
            ESP_LOGW(kTag, "BLE SMOKE: heard %u Pip peer(s); still advertising; internal RAM %u KB free",
                     static_cast<unsigned>(n), static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
        } else {
            ESP_LOGE(kTag, "BLE SMOKE: BLE did not start");
        }
    }
#endif

    xTaskCreate(input_task, "input", 4096, has_touch ? &s_events : nullptr, 5, nullptr);

    uint32_t next_battery = now_ms() + kBatteryPollMs;
    uint32_t last_input_at = now_ms();
    bool save_pending = false;
    uint32_t first_unsaved_at = 0;
    uint32_t last_change_at = 0;
    bool environment_was_open = false;
    uint32_t next_indoor_read = 0;
    uint32_t next_history_try = 0;
    uint32_t notes_first_unsaved_at = 0;
    uint32_t notes_last_change_at = 0;
    uint32_t sudoku_first_unsaved_at = 0;
    uint32_t sudoku_last_change_at = 0;
    uint32_t life_first_unsaved_at = 0;
    uint32_t life_last_change_at = 0;
    bool net_busy = true;  // poll the first status soon: a sync may have been requested
    uint32_t last_net_revision = 0;
    uint32_t net_poll_until = now_ms() + kNetRequestPollMs;
    auto ms_until = [](uint32_t at, uint32_t now) {
        return static_cast<int32_t>(at - now) > 0 ? at - now : 0;
    };
    auto idle_sleep_ms = []() {  // shell is static: no capture
        return shell.life_open() ? kLifeIdleSleepMs : shell.reading() ? kReaderIdleSleepMs : kIdleSleepMs;
    };
    // Draws at once, for "getting ready" frames before the Reader's slow work.
    auto draw_now = [&canvas]() {
        pip::gfx::Turn turn;
        {
            BookLock lock;
            turn = shell.render(canvas);
        }
        pip::services::display_submit(canvas.data(), RefreshHint::Page, 0, turn);
    };
    while (true) {
        const uint32_t now = now_ms();
        uint32_t wait = std::min({shell.ms_until_next_tick(now), ms_until(next_battery, now),
                                  ms_until(last_input_at + idle_sleep_ms(), now), pip::reader::ms_until_save(now),
                                  pip::reader::ms_until_covers(shell)});
        if (save_pending) {
            wait = std::min({wait, ms_until(last_change_at + kSaveQuietMs, now),
                             ms_until(first_unsaved_at + kSaveMaxDelayMs, now)});
        }
        if (net_busy || static_cast<int32_t>(net_poll_until - now) > 0) {
            wait = std::min(wait, kNetPollMs);
        }
        if (s_scan_active || (s_social_started && pip::social::ble::discoverable())) {
            wait = std::min(wait, kSocialPollMs);  // refresh "Looking...", catch the scan ending, take hellos
        }
#ifdef PIP_HOP_TEST
        wait = std::min<uint32_t>(wait, 100);  // time each trial to ~0.1 s
#endif
        if (s_notes_unsaved) {
            wait = std::min({wait, ms_until(notes_last_change_at + kNotesSaveQuietMs, now),
                             ms_until(notes_first_unsaved_at + kNotesSaveMaxMs, now)});
        }
        if (s_life_unsaved) {
            wait = std::min({wait, ms_until(life_last_change_at + kLifeSaveQuietMs, now),
                             ms_until(life_first_unsaved_at + kLifeSaveMaxMs, now)});
        }
        if (s_sudoku_unsaved) {
            wait = std::min({wait, ms_until(sudoku_last_change_at + kSudokuSaveQuietMs, now),
                             ms_until(sudoku_first_unsaved_at + kSudokuSaveMaxMs, now)});
        }
        if (shell.environment_open()) {
            wait = std::min(wait, ms_until(next_indoor_read, now));
        }
        if (pip::voice::recorder_running()) {
            wait = std::min<uint32_t>(wait, 500);  // the length cap
        }
#ifdef PIP_JOIN_TEST
        wait = std::min<uint32_t>(wait, 1000);
#endif
        if (s_wall_valid) {
            if (pip::env::wants_reading(s_sleep.history, wall_now())) {
                wait = std::min(wait, ms_until(next_history_try, now));
            } else {
                const int64_t to_next = pip::env::seconds_to_next_slot(wall_now());
                wait = std::min(wait, static_cast<uint32_t>(to_next * 1000 + 500));
            }
        }

        Event event;
        uint32_t first_input_at = 0;
        if (xQueueReceive(s_events, &event, pdMS_TO_TICKS(wait)) == pdTRUE) {
            first_input_at = now_ms();
            last_input_at = first_input_at;
            BookLock lock;  // a tap may tick an item off
            do {  // take everything already queued, then draw once
                if (event.kind == pip::input::Kind::ButtonsBoth) {
                    ESP_LOGI(kTag, "buttons Up and Down held together");
                } else if (!pip::input::is_touch(event.kind)) {
                    ESP_LOGI(kTag, "button %s %s", pip::input::button_name(event.button),
                             pip::input::kind_name(event.kind));
                }
                shell.handle(event, now_ms());
            } while (xQueueReceive(s_events, &event, 0) == pdTRUE);
        }
        update_about(shell);  // cheap; redraws only on a change
        if (static_cast<int32_t>(now_ms() - next_battery) >= 0) {
            apply_battery(shell, read_battery());
            next_battery = now_ms() + kBatteryPollMs;
            if (s_power == pip::state::BatteryLevel::Critical) {
                go_to_sleep(shell, canvas, storage_ok, "battery nearly empty");  // asks to be charged
            }
        }

        // The network service: requests from the screen, its status for the
        // screen, and a freshly synced clock.
        // A low battery refuses new radio work (plan §3.6); stopping, closing
        // and forgetting still go through.
        using NetRequest = pip::ui::Shell::NetRequest;
        using SocialRequest = pip::ui::Shell::SocialRequest;
        const bool radio_ok = pip::state::radio_allowed(s_power);
        NetRequest request = shell.take_net_request();
        if (!radio_ok && (request == NetRequest::StartSetup || request == NetRequest::SyncClock ||
                          request == NetRequest::OpenPortal || request == NetRequest::Survey ||
                          request == NetRequest::Check || request == NetRequest::Listen ||
                          request == NetRequest::StartCapture)) {
            ESP_LOGI(kTag, "battery low: a Wi-Fi request refused");
            shell.radio_refused(now_ms());
            request = NetRequest::None;
        }
        switch (request) {
        case pip::ui::Shell::NetRequest::StartSetup:
            pip::net::request_setup();
            break;
        case pip::ui::Shell::NetRequest::StopSetup:
            pip::net::request_setup_stop();
            break;
        case pip::ui::Shell::NetRequest::SyncClock:
            pip::net::request_sync();
            break;
        case pip::ui::Shell::NetRequest::Forget:
            pip::net::request_forget();
            break;
        case pip::ui::Shell::NetRequest::OpenPortal:
            pip::net::request_portal();
            break;
        case pip::ui::Shell::NetRequest::ClosePortal:
            pip::net::request_portal_stop();
            break;
        case pip::ui::Shell::NetRequest::ForgetNetwork:
            pip::net::request_forget_network(shell.forget_slot());
            break;
        case pip::ui::Shell::NetRequest::Survey:
            pip::net::request_survey();
            break;
        case pip::ui::Shell::NetRequest::Check:
            pip::net::request_check();
            break;
        case pip::ui::Shell::NetRequest::Listen:
            pip::net::request_listen(shell.listen_channel());
            break;
        case pip::ui::Shell::NetRequest::StopListen:
            pip::net::request_listen_stop();
            break;
        case pip::ui::Shell::NetRequest::StartCapture:
            ensure_card();  // the writer needs the card mounted; it stays so until sleep
            pip::net::request_capture_start(shell.capture_filter(), shell.capture_index());
            break;
        case pip::ui::Shell::NetRequest::StopCapture:
            pip::net::request_capture_stop();
            break;
        case pip::ui::Shell::NetRequest::None:
            break;
        }
        if (request != pip::ui::Shell::NetRequest::None) {
            net_poll_until = now_ms() + kNetRequestPollMs;
        }
        // Nearby tool (BLE, plan §4.2). BLE starts on first use; it coexists
        // with Wi-Fi, so it doesn't gate on net activity.
        SocialRequest social = shell.take_social_request();
        if (!radio_ok && (social == SocialRequest::LookAround ||
                          (social == SocialRequest::SetDiscoverable && shell.discoverable_wanted()))) {
            ESP_LOGI(kTag, "battery low: a Bluetooth request refused");
            shell.radio_refused(now_ms());  // Visible flips back when set_social() confirms it's off
            social = SocialRequest::None;
        }
        switch (social) {
        case pip::ui::Shell::SocialRequest::SetDiscoverable:
            if (ensure_social()) {
                const bool on = shell.discoverable_wanted();
                // Visible also means open to meet: hello from other Pips is accepted (Stage 1 part 2).
                pip::social::ble::set_discoverable(
                    on, social_mood(), on ? pip::social::kFlagDiscoverable | pip::social::kFlagOpenToMeet : 0);
            }
            break;
        case pip::ui::Shell::SocialRequest::LookAround:
            if (ensure_social()) {
                pip::social::ble::start_scan(kLookAroundMs);
                s_scan_active = true;
            }
            break;
        case pip::ui::Shell::SocialRequest::ResetIdentity:
            new_identity();
            if (storage_ok) {
                save_social();
            }
            if (s_social_started) {
                pip::social::ble::set_identity(s_social_id, s_social_seed);
            }
            ESP_LOGI(kTag, "social: new identity");
            break;
        case pip::ui::Shell::SocialRequest::None:
            break;
        }
        // A finished look-around: when Visible, say hello to the Pips it heard
        // (Stage 1 part 2), then fold them all into the encounter journal.
        if (s_scan_active && s_social_started && !pip::social::ble::scanning()) {
            if (!s_greet_started && pip::social::ble::discoverable() && pip::social::ble::heard_count() > 0) {
                s_greet_started = true;
                pip::social::ble::start_greeting();
            } else if (!pip::social::ble::greeting()) {
                s_scan_active = false;
                s_greet_started = false;
                collect_sightings(shell);
            }
        }
        if (s_social_started) {
            collect_greetings(shell);  // Pips that said hello to this one
        }
        if (shell.nearby_open() || s_social_started) {
            shell.set_social(s_social_id, pip::social::ble::discoverable(),
                             pip::social::ble::scanning() || pip::social::ble::greeting(),
                             pip::social::ble::heard_count());
        }
        const pip::net::Status status = pip::net::status();
        if (status.revision != last_net_revision) {
            last_net_revision = status.revision;
            take_survey(shell, storage_ok);  // a scan ends with a status change
        }
        if (status.activity == pip::net::Activity::Checking || shell.wifi_open()) {
            static pip::net::Diagnosis diagnosis;
            diagnosis = pip::net::diagnosis();
            shell.set_diagnosis(diagnosis);
        }
        if (status.activity == pip::net::Activity::Listening || shell.wifi_open()) {
            static pip::net::Listening listening;  // not on this stack
            listening = pip::net::listening();
            shell.set_listening(listening, now_ms());
#ifndef PIP_HOP_TEST
            collect_pwn_sightings(shell);  // fold any Pwnagotchis heard into the journal (plan §4.2, Stage 2)
#endif
            if (listening.running) {
                collect_listen_networks(shell);  // add up networks new to Pip (plan §4.3)
                s_listen_session = true;
            }
        }
        if (s_listen_session && status.activity != pip::net::Activity::Listening) {
            finish_listen_networks(shell, storage_ok);  // one count for the whole session
        }
        shell.set_net(status);
#ifdef PIP_HOP_TEST
        hop_test_tick(status);
        last_input_at = now_ms();  // stays awake between trials
#endif
        net_busy = status.activity != pip::net::Activity::Off;
        if (net_busy) {
            last_input_at = now_ms();  // no idle sleep while setup or a sync runs
        }
        take_synced_clock(shell);
        take_fetched_weather(shell, storage_ok);
#ifdef PIP_JOIN_TEST
        {
            // Wi-Fi join test build: awake, syncing again 15, 40 or 90 s after
            // each sync ends.
            static constexpr uint32_t kGapsMs[] = {15000, 40000, 90000};
            static uint32_t idle_since = 0;
            static int cycle = 0;
            last_input_at = now_ms();
            if (status.activity != pip::net::Activity::Off) {  // no second ~900-byte copy on this stack
                idle_since = 0;
            } else if (idle_since == 0) {
                idle_since = now_ms();
            } else if (now_ms() - idle_since >= kGapsMs[cycle % 3]) {
                ESP_LOGW(kTag, "JOIN TEST: cycle %d, %u s after the last", cycle + 1,
                         static_cast<unsigned>(kGapsMs[cycle % 3] / 1000));
                ++cycle;
                idle_since = 0;
                pip::net::request_sync();
                net_busy = true;
            }
        }
#endif
        if (s_restore_ready) {
            restore_backup(shell, canvas, storage_ok);
        }
        if (pip::net::take_restart()) {
            restart_into_update(shell, canvas, storage_ok);
        }

        // Environment: read the indoor sensor on opening, then every 30 s.
        const bool environment_open = shell.environment_open();
        if (environment_open &&
            (!environment_was_open || static_cast<int32_t>(now_ms() - next_indoor_read) >= 0)) {
            take_indoor(shell);
            next_indoor_read = now_ms() + kIndoorReadMs;
        }
        environment_was_open = environment_open;
        // The history: the first reading of each half hour, awake or not.
        if (s_wall_valid && pip::env::wants_reading(s_sleep.history, wall_now()) &&
            static_cast<int32_t>(now_ms() - next_history_try) >= 0) {
            next_history_try = now_ms() + kHistoryRetryMs;
            take_indoor(shell);
        }
        if (s_clock_pending && !s_timer.active()) {
            s_clock_pending = false;
            adopt_wall_clock(shell, s_pending_offset);
            ESP_LOGI(kTag, "the synced time now applies");
        }
        shell.tick(now_ms());

        switch (shell.take_chime()) {
        case pip::ui::Shell::Chime::WorkDone:
            bsp::buzzer_play(kWorkDoneChime, std::size(kWorkDoneChime));
            break;
        case pip::ui::Shell::Chime::BreakDone:
            bsp::buzzer_play(kBreakDoneChime, std::size(kBreakDoneChime));
            break;
        case pip::ui::Shell::Chime::Holiday:
            play_holiday_tune(shell.tune_occasion());
            break;
        case pip::ui::Shell::Chime::LifeTenUp:
            bsp::buzzer_play(kLifeTenUpBeep, std::size(kLifeTenUpBeep));
            break;
        case pip::ui::Shell::Chime::LifeTenDown:
            bsp::buzzer_play(kLifeTenDownBeep, std::size(kLifeTenDownBeep));
            break;
        case pip::ui::Shell::Chime::None:
            break;
        }
        // Focus changes come from deliberate actions and are rare: save them right away.
        if (shell.take_focus_changed() && storage_ok) {
            save_focus();
        }
        if (shell.take_sleep_request()) {
            go_to_sleep(shell, canvas, storage_ok, "Up and Down held");
        }
        if (static_cast<int32_t>(now_ms() - (last_input_at + idle_sleep_ms())) >= 0) {
            go_to_sleep(shell, canvas, storage_ok, "idle");
        }

        // Notes: edits from the phone page or ticks on the screen, saved once they pause.
        bool notes_changed = shell.take_notes_changed();
        if (s_notes_edited_on_web.exchange(false)) {
            BookLock lock;
            shell.notes_updated();
            notes_changed = true;
        }
        if (notes_changed) {
            if (!s_notes_unsaved) {
                s_notes_unsaved = true;
                notes_first_unsaved_at = now_ms();
            }
            notes_last_change_at = now_ms();
        }
        if (s_notes_unsaved && storage_ok &&
            (static_cast<int32_t>(now_ms() - (notes_last_change_at + kNotesSaveQuietMs)) >= 0 ||
             static_cast<int32_t>(now_ms() - (notes_first_unsaved_at + kNotesSaveMaxMs)) >= 0)) {
            save_notes("changes");
        }

        save_shell_events(shell);  // the Journal: events from focus, Sudoku and the Wi-Fi tool

        // Voice notes' settings (plan §4.1): a new keep choice, and minutes transcribed.
        if (shell.take_voice_settings_changed() && storage_ok) {
            s_voice_settings.keep_days = shell.voice_settings().keep_days;
            save_voice_settings();
            expire_voice_notes(shell);
        }
        if (const uint32_t used = s_voice_usage_pending.exchange(0); used > 0) {
            pip::voice::add_usage(s_voice_settings, shell.month_at(now_ms()), used);
            if (storage_ok) {
                save_voice_settings();
            }
            shell.set_voice_settings(s_voice_settings);
        }

        // Voice notes: start, stop and delete from the screen; the cap; the phone page's deletions.
        switch (shell.take_voice_request()) {
        case pip::ui::Shell::VoiceRequest::Start:
            start_voice(shell);
            break;
        case pip::ui::Shell::VoiceRequest::Stop:
            stop_voice(shell);
            break;
        case pip::ui::Shell::VoiceRequest::Delete:
            delete_voice(shell.voice_to_delete());
            refresh_voice(shell);
            break;
        case pip::ui::Shell::VoiceRequest::SaveAsNote:
            shell.voice_noted(voice_to_note(shell.voice_selected()), now_ms());
            break;
        case pip::ui::Shell::VoiceRequest::Transcribe:
            request_transcription();
            break;
        case pip::ui::Shell::VoiceRequest::AddItems: {
            const pip::ui::Shell::VoiceAdd &add = shell.voice_add();
            std::string line;
            const bool added = voice_add_items(add.name, add.list, add.items, line);
            shell.voice_added(added, line.c_str(), added, now_ms());
            break;
        }
        case pip::ui::Shell::VoiceRequest::UndoAdd: {
            std::string line;
            const bool undone = undo_voice_add(shell.voice_selected(), line);
            shell.voice_added(undone, line.c_str(), false, now_ms());
            break;
        }
        case pip::ui::Shell::VoiceRequest::None:
            break;
        }
        if (pip::voice::recorder_running()) {
            last_input_at = now_ms();  // no idle sleep while recording
            if (pip::voice::recorder_bytes() >= pip::voice::kMaxSeconds * pip::voice::kBytesPerSecond) {
                stop_voice(shell);
            }
        }
        if (s_voice_changed.exchange(false)) {
            refresh_voice(shell);
        }

        // The Reader: the card, preparing books, laying out pages, places.
        pip::reader::service(shell, ensure_card, draw_now);
        // Pictures: the Images tool, and the sleep screen's choice.
        pip::pictures::service(shell, ensure_card);

        // How Pip is held, saved as soon as Settings changes it.
        if (shell.take_screen_changed() && storage_ok) {
            save_screen(shell);
        }

        // Life totals, saved once taps pause.
        if (shell.take_life_changed()) {
            if (!s_life_unsaved) {
                s_life_unsaved = true;
                life_first_unsaved_at = now_ms();
            }
            life_last_change_at = now_ms();
        }
        if (s_life_unsaved && storage_ok &&
            (static_cast<int32_t>(now_ms() - (life_last_change_at + kLifeSaveQuietMs)) >= 0 ||
             static_cast<int32_t>(now_ms() - (life_first_unsaved_at + kLifeSaveMaxMs)) >= 0)) {
            save_life("taps");
        }

        // Sudoku moves, saved once they pause.
        if (shell.take_sudoku_changed()) {
            if (!s_sudoku_unsaved) {
                s_sudoku_unsaved = true;
                sudoku_first_unsaved_at = now_ms();
            }
            sudoku_last_change_at = now_ms();
        }
        if (s_sudoku_unsaved && storage_ok &&
            (static_cast<int32_t>(now_ms() - (sudoku_last_change_at + kSudokuSaveQuietMs)) >= 0 ||
             static_cast<int32_t>(now_ms() - (sudoku_first_unsaved_at + kSudokuSaveMaxMs)) >= 0)) {
            save_sudoku("moves");
        }

        // Batch saves of Pip's state to spare the flash: once changes settle, or after a maximum delay.
        if (engine.take_changed()) {
            if (!save_pending) {
                save_pending = true;
                first_unsaved_at = now_ms();
            }
            last_change_at = now_ms();
        }
        if (save_pending && storage_ok &&
            (static_cast<int32_t>(now_ms() - (last_change_at + kSaveQuietMs)) >= 0 ||
             static_cast<int32_t>(now_ms() - (first_unsaved_at + kSaveMaxDelayMs)) >= 0)) {
            save_pending = false;
            save_pet("changes");
        }

        const RefreshHint hint = shell.pending_hint();
        if (hint == RefreshHint::None) {
            continue;
        }
        // Hand the frame to the display task and go straight back to input;
        // the display task merges frames that arrive while the panel is busy.
        pip::gfx::Turn turn;
        {
            BookLock lock;
            turn = shell.render(canvas);
        }
        pip::services::display_submit(canvas.data(), hint, first_input_at, turn);
    }
}
