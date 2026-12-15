# pwnagotchi.cpp, stage1.cpp and encounters.cpp are host-buildable (see
# host/CMakeLists.txt, which globs this directory). ble.cpp is device-only
# (NimBLE) and host/CMakeLists.txt removes it from the host build.
idf_component_register(
    SRCS "pwnagotchi.cpp" "stage1.cpp" "encounters.cpp" "ble.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES json bt esp_timer esp_hw_support
)
