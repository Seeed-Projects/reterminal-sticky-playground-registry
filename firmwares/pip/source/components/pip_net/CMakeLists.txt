# Wi-Fi setup, encrypted credentials, SNTP, the phone page and the weather
# (docs/ARCHITECTURE_PLAN.md §3.13, §3.15), and listening with capture (§4.3).
# Device only, apart from wire.cpp, survey.cpp, listen.cpp and pcap.cpp, which
# host/CMakeLists.txt also builds. mDNS comes from idf_component.yml.
idf_component_register(
    SRCS "capture.cpp" "credentials.cpp" "diagnose.cpp" "editor.cpp" "fetch.cpp" "link.cpp" "listen.cpp"
         "listening.cpp" "pcap.cpp" "portal.cpp" "service.cpp" "survey.cpp" "transcribe.cpp" "wire.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES pip_env pip_notes pip_social pip_state pip_update esp_app_format json esp-tls esp_http_client
                  esp_wifi esp_netif esp_event esp_http_server nvs_flash nvs_sec_provider efuse lwip esp_timer
                  esp_hw_support esp_ringbuf freertos heap log
)

# First-save test: idf.py -B build-firstsave -DPIP_FIRST_SAVE_TEST=1 build
# Boots as a unit with no HMAC key would (nothing saved, the store unopened),
# though this one has its key. The first save then opens the real store:
# nothing is erased or burned. Flash the normal build back after.
if(PIP_FIRST_SAVE_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PIP_FIRST_SAVE_TEST=1)
endif()
