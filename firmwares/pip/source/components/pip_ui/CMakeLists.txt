# Host-buildable: no ESP-IDF dependencies (host/CMakeLists.txt builds the same sources).
# From pip_net it uses only pip/net/status.h, which has none either.
idf_component_register(
    SRCS
        "chrome.cpp"
        "env_screen.cpp"
        "hit.cpp"
        "images_screen.cpp"
        "home_screen.cpp"
        "journal_screen.cpp"
        "life_screen.cpp"
        "nearby_screen.cpp"
        "notes_screen.cpp"
        "pip_art.cpp"
        "qr.cpp"
        "reader_fonts.cpp"
        "reader_screen.cpp"
        "refresh.cpp"
        "screens.cpp"
        "settings.cpp"
        "shell.cpp"
        "sudoku_screen.cpp"
        "voice_screen.cpp"
        "wifi_screen.cpp"
    INCLUDE_DIRS "include"
    REQUIRES pip_books pip_gfx pip_input pip_state pip_pet pip_focus pip_notes pip_env pip_net pip_social pip_sudoku pip_voice qrcodegen
)
