# Host-buildable: host/CMakeLists.txt builds the same sources against ESP-IDF's copy of cJSON.
idf_component_register(
    SRCS "history.cpp" "weather.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES json
)
