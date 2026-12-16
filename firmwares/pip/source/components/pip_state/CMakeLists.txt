# Host-buildable: host/CMakeLists.txt builds the same sources against ESP-IDF's copy of cJSON.
idf_component_register(
    SRCS "battery.cpp" "clock.cpp" "journal.cpp" "life.cpp" "pet_state.cpp" "screen.cpp" "zone.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES json
)
