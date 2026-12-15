# Sticky Bunny 0.1.3's seeed_epaper (MIT), with its identifiers renamed
# seeed_epaper_ -> seeed_epaper2_ so it can sit beside the older copy in
# components/seeed_epaper. Pip uses it to probe the panel controller and to
# drive SSD2677 panels; SSD1677 panels keep the older copy (README.md).
idf_component_register(
    SRCS
        "epaper2_panel.c"
        "driver/uc8179.c"
        "driver/ssd1677.c"
        "driver/ssd2677.c"
    INCLUDE_DIRS
        "."
    REQUIRES
        driver
        esp_timer
        debug_logging
)
