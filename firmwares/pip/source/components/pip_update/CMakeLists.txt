idf_component_register(
    SRCS "update.cpp"
    INCLUDE_DIRS "include"
    REQUIRES app_update
    PRIV_REQUIRES bsp_sticky bootloader_support esp_app_format log vfs
)
