#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "esp_ota_ops.h"

// Firmware updates from the microSD card (docs/ARCHITECTURE_PLAN.md §3.14).
//
// Put app images (build/pip_firmware.bin) in /pip/update/ on the card. At
// boot, the first .bin there in name order that hasn't been applied is
// checked (an ESP32-S3 image of this same project, different from the
// running build), written to the other OTA slot (esp_ota_end verifies the
// image's own SHA-256), renamed <name>.applied so it is never retried, and
// set to boot next. The new image must confirm itself (after drawing its
// first frame); if it fails first, the bootloader returns to the previous
// image. Images are not signed yet; that is a release requirement (§3.15).
namespace pip::update {

enum class Result : uint8_t { NoCard, NothingToDo, Installed, Failed };

const char *result_name(Result result);

// Logs the running slot and build, its OTA state, and any image that was
// rolled back.
void log_boot_slot();

// Mounts the card, installs at most one image and leaves the card mounted
// (call bsp::sd_unmount() afterwards). `on_start` runs once an image has been
// accepted, before writing begins, e.g. to show an "updating" screen.
Result install_from_sd(void (*on_start)(const char *version));

// An image arriving in pieces (the phone page's upload), with the same checks
// as one from the card, written straight into the other OTA slot. The new
// image must still confirm itself after its first frame, or the bootloader
// returns to this one.
class Upload {
public:
    // The image, segment and app headers at the start of every image.
    static constexpr size_t kHeadBytes = 24 + 8 + 256;

    Upload() = default;
    Upload(const Upload &) = delete;
    Upload &operator=(const Upload &) = delete;
    ~Upload() { abort(); }

    // Checks the first kHeadBytes of an image of `image_size` bytes and starts
    // writing. nullptr when accepted; otherwise a sentence for the page.
    const char *begin(const uint8_t *head, size_t size, size_t image_size);
    // The whole image, from its first byte on, in any number of pieces.
    esp_err_t write(const uint8_t *data, size_t size);
    // Verifies the image (its SHA-256 included) and sets it to boot next.
    esp_err_t finish();
    void abort();
    const char *version() const { return version_; }

private:
    const esp_partition_t *target_ = nullptr;
    esp_ota_handle_t handle_ = 0;
    bool open_ = false;
    char version_[32] = "";
};

}  // namespace pip::update
