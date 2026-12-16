idf_component_register(
    SRCS
        "board.cpp"
        "buttons.cpp"
        "buzzer.cpp"
        "display.cpp"
        "fuel_gauge.cpp"
        "power.cpp"
        "rtc.cpp"
        "sdcard.cpp"
        "sht40.cpp"
        "touch.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_spi esp_driver_ledc esp_hw_support freertos
    PRIV_REQUIRES seeed_epaper seeed_epaper2 fatfs sdmmc esp_driver_sdspi
)
