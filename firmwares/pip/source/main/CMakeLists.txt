idf_component_register(
    SRCS "main.cpp" "app_state.cpp" "battery.cpp" "environment.cpp" "input.cpp" "records.cpp" "sleep.cpp"
         "social.cpp" "test_builds.cpp" "voice_notes.cpp" "web.cpp" "wifi.cpp" "pictures.cpp" "reader.cpp"
    INCLUDE_DIRS "."
    REQUIRES bsp_sticky pip_backup pip_books pip_focus pip_gfx pip_input pip_net pip_notes pip_pet pip_services pip_social pip_state pip_storage pip_sudoku pip_ui pip_voice
             pip_update app_update esp_hw_support esp_timer heap freertos json log
)

# BLE Stage 1 bring-up smoke build: idf.py -B build-ble -DPIP_BLE_SMOKE=1 build
# At boot Pip starts NimBLE, advertises its Stage 1 profile and runs one 10 s
# passive scan, logging how many Pip peers it heard (counts only), then keeps
# advertising so a BLE scanner can confirm it. The normal build starts BLE only
# when the Nearby tool asks for it.
if(PIP_BLE_SMOKE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_BLE_SMOKE=1)
endif()

# Torture-test build for storage: idf.py -B build-stress -DPIP_STORAGE_STRESS=1 build
if(PIP_STORAGE_STRESS)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_STORAGE_STRESS=1)
endif()

# Flat-battery test build: idf.py -B build-discharge -DPIP_DISCHARGE_TEST=1 build
# On battery, saves pet.json continuously until the battery is empty (the
# power cut) and logs the fuel gauge every minute to discharge.txt in
# userdata (the full-discharge check). Every boot logs what it loaded. On USB
# it prints the log; tools/discharge_check.py checks it. Restore userdata
# and flash the normal build afterwards.
if(PIP_DISCHARGE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_DISCHARGE_TEST=1)
endif()

# Sleep/wake endurance build: idf.py -B build-cycle -DPIP_SLEEP_CYCLE_TEST=1 build
# Every boot sleeps again right after its first frame, with a 3 s timer wake.
if(PIP_SLEEP_CYCLE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_SLEEP_CYCLE_TEST=1)
endif()

# Indoor history wake test: idf.py -B build-history -DPIP_HISTORY_TEST=1 build
# Sleep wakes for the history every 60 s instead of each half hour.
if(PIP_HISTORY_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_HISTORY_TEST=1)
endif()

# Sleep picture test: idf.py -B build-picture -DPIP_PICTURE_TEST=1 build
# With "A new picture every hour" chosen, every timer wake comes after 120 s
# and turns the pictures, so a run on battery shows their cost. The last
# sleep's battery summary is kept in power.txt and logged at each boot.
if(PIP_PICTURE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_PICTURE_TEST=1)
endif()

# Low battery test: idf.py -B build-battery -DPIP_BATTERY_TEST=1 build
# Pretends the battery starts at 20% on battery power and drops 3 points at
# each reading, one a minute: low (no radio) after ~2 min, nearly empty (the
# "charge me" sleep) after ~5 min. RTC memory keeps the pretend level through
# deep sleep, so a wake afterwards is still nearly empty.
if(PIP_BATTERY_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_BATTERY_TEST=1)
endif()

# Hopping detection test: idf.py -B build-hop -DPIP_HOP_TEST=1 build
# Runs listen sessions back to back (hopping 1-11) and logs "HOPTEST" lines:
# how long each took to hear a Pwnagotchi, with the wall time, to line up
# with tools/lab_hop.sh's schedule on the lab peer. The Pwnagotchis it hears
# aren't recorded in the encounter journal, but networks new to Pip still
# count in the Journal, as in any Listen session. Flash the normal build back
# after.
if(PIP_HOP_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_HOP_TEST=1)
endif()

# Wi-Fi join test: idf.py -B build-join -DPIP_JOIN_TEST=1 build
# Stays awake and syncs again and again, 15, 40 or 90 s after the last one
# ended, to count failed joins and whether the retry recovers them.
if(PIP_JOIN_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_JOIN_TEST=1)
endif()

# Rollback test image: idf.py -B build-rollback -DPIP_ROLLBACK_TEST=1 build
# It aborts before confirming itself, so the bootloader must return to the previous image.
if(PIP_ROLLBACK_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_ROLLBACK_TEST=1)
endif()
