# Host-buildable: no ESP-IDF dependencies (host/CMakeLists.txt builds the same sources).
idf_component_register(
    SRCS "engine.cpp" "outfit.cpp"
    INCLUDE_DIRS "include"
    REQUIRES pip_state
)
