# Host-buildable: host/CMakeLists.txt builds the same source against ESP-IDF's copy of cJSON.
# From pip_net it uses only wire.cpp's checks and pip/net/settings.h.
idf_component_register(
    SRCS "backup.cpp"
    INCLUDE_DIRS "include"
    REQUIRES pip_net
    PRIV_REQUIRES pip_books pip_notes pip_state pip_sudoku pip_voice json
)
