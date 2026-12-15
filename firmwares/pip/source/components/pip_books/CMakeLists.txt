# Books: zip, XML, EPUB and TXT into Pip's book text, pages laid out from it,
# and covers. Host-buildable (host/CMakeLists.txt builds it with
# inflate_zlib.cpp and jpeg_libjpeg.cpp in place of inflate_rom.cpp and
# jpeg_rom.cpp, which use the ESP32-S3 ROM's inflate and TJpgDec).
idf_component_register(
    SRCS "book.cpp" "cover.cpp" "epub.cpp" "flatten.cpp" "inflate_rom.cpp" "io.cpp" "jpeg_rom.cpp" "layout.cpp"
         "places.cpp" "xml.cpp" "zip.cpp"
    INCLUDE_DIRS "include"
    REQUIRES pip_gfx
    PRIV_REQUIRES esp_rom esp_timer heap json
)
