# Voice notes. voice.cpp and extract.cpp are host-buildable (host/CMakeLists.txt builds it too);
# recorder.cpp is the device's capture path.
idf_component_register(
    SRCS "extract.cpp" "recorder.cpp" "voice.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES bsp_sticky esp_driver_i2s esp_driver_gpio esp_ringbuf esp_timer freertos heap json log vfs
)
