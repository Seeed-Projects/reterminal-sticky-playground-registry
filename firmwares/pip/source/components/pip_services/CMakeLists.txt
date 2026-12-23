idf_component_register(
    SRCS "display_service.cpp"
    INCLUDE_DIRS "include"
    REQUIRES pip_ui esp_common
    PRIV_REQUIRES bsp_sticky pip_gfx freertos esp_timer heap log
)
