#include "pip/update/update.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <dirent.h>

#include "bsp_sticky/sdcard.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"

namespace pip::update {
namespace {

constexpr char kTag[] = "update";
constexpr char kUpdateDir[] = "/sdcard/pip/update";
constexpr size_t kChunk = 4096;

const char *state_name(esp_ota_img_states_t state)
{
    switch (state) {
    case ESP_OTA_IMG_NEW:
        return "new";
    case ESP_OTA_IMG_PENDING_VERIFY:
        return "pending verify";
    case ESP_OTA_IMG_VALID:
        return "valid";
    case ESP_OTA_IMG_INVALID:
        return "invalid";
    case ESP_OTA_IMG_ABORTED:
        return "aborted";
    case ESP_OTA_IMG_UNDEFINED:
        return "undefined";
    }
    return "?";
}

bool ends_with_bin(const std::string &name)
{
    if (name.size() < 4) {
        return false;
    }
    std::string tail = name.substr(name.size() - 4);
    std::transform(tail.begin(), tail.end(), tail.begin(), [](unsigned char c) { return std::tolower(c); });
    return tail == ".bin";
}

static_assert(Upload::kHeadBytes ==
                  sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t),
              "the image layout changed");

// Reads the image and app headers at the start of a candidate file.
bool read_description(FILE *file, esp_app_desc_t &desc)
{
    esp_image_header_t image = {};
    esp_image_segment_header_t segment = {};
    if (std::fread(&image, sizeof(image), 1, file) != 1 || std::fread(&segment, sizeof(segment), 1, file) != 1 ||
        std::fread(&desc, sizeof(desc), 1, file) != 1) {
        return false;
    }
    return image.magic == ESP_IMAGE_HEADER_MAGIC && image.chip_id == ESP_CHIP_ID_ESP32S3 &&
           desc.magic_word == ESP_APP_DESC_MAGIC_WORD;
}

void set_aside(const std::string &path, const char *suffix)
{
    const std::string renamed = path + suffix;
    std::remove(renamed.c_str());
    if (std::rename(path.c_str(), renamed.c_str()) != 0) {
        ESP_LOGW(kTag, "could not rename %s", path.c_str());
    }
}

}  // namespace

const char *result_name(Result result)
{
    switch (result) {
    case Result::NoCard:
        return "no card";
    case Result::NothingToDo:
        return "nothing to do";
    case Result::Installed:
        return "installed";
    case Result::Failed:
        return "failed";
    }
    return "?";
}

void log_boot_slot()
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *app = esp_app_get_description();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    esp_ota_get_state_partition(running, &state);
    ESP_LOGI(kTag, "running %s: %s %s (built %s %s), %s", running->label, app->project_name, app->version, app->date,
             app->time, state_name(state));
    const esp_partition_t *invalid = esp_ota_get_last_invalid_partition();
    if (invalid != nullptr) {
        esp_app_desc_t bad = {};
        if (esp_ota_get_partition_description(invalid, &bad) == ESP_OK) {
            ESP_LOGW(kTag, "rolled back: %s holds %s %s, which failed before confirming itself", invalid->label,
                     bad.project_name, bad.version);
        }
    }
}

const char *Upload::begin(const uint8_t *head, size_t size, size_t image_size)
{
    abort();
    esp_image_header_t image = {};
    esp_app_desc_t desc = {};
    if (size < kHeadBytes) {
        return "That file is too short to be firmware.";
    }
    std::memcpy(&image, head, sizeof(image));
    std::memcpy(&desc, head + sizeof(image) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (image.magic != ESP_IMAGE_HEADER_MAGIC || image.chip_id != ESP_CHIP_ID_ESP32S3 ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        return "That isn't firmware for Pip's chip.";
    }
    const esp_app_desc_t *running = esp_app_get_description();
    if (std::strncmp(desc.project_name, running->project_name, sizeof(desc.project_name)) != 0) {
        return "That firmware isn't Pip's (a spike or another project?).";
    }
    if (std::memcmp(desc.app_elf_sha256, running->app_elf_sha256, sizeof(desc.app_elf_sha256)) == 0) {
        return "That's the firmware Pip is already running.";
    }
    target_ = esp_ota_get_next_update_partition(nullptr);
    if (target_ == nullptr || image_size > target_->size) {
        return "That file is too big for Pip.";
    }
    // The real size, so only that much is erased (see install_from_sd).
    if (esp_ota_begin(target_, image_size, &handle_) != ESP_OK) {
        return "Pip couldn't start writing the firmware.";
    }
    open_ = true;
    std::snprintf(version_, sizeof(version_), "%s", desc.version);
    ESP_LOGI(kTag, "upload: installing %s (built %s %s) into %s", desc.version, desc.date, desc.time, target_->label);
    return nullptr;
}

esp_err_t Upload::write(const uint8_t *data, size_t size)
{
    return open_ ? esp_ota_write(handle_, data, size) : ESP_ERR_INVALID_STATE;
}

esp_err_t Upload::finish()
{
    if (!open_) {
        return ESP_ERR_INVALID_STATE;
    }
    open_ = false;
    esp_err_t result = esp_ota_end(handle_);  // verifies the image, including its SHA-256
    if (result == ESP_OK) {
        result = esp_ota_set_boot_partition(target_);
    }
    if (result == ESP_OK) {
        ESP_LOGI(kTag, "upload: %s boots next and must confirm itself", target_->label);
    } else {
        ESP_LOGE(kTag, "upload: not installed: %s", esp_err_to_name(result));
    }
    return result;
}

void Upload::abort()
{
    if (open_) {
        esp_ota_abort(handle_);
        open_ = false;
        ESP_LOGW(kTag, "upload: stopped; nothing changed");
    }
}

Result install_from_sd(void (*on_start)(const char *version))
{
    if (!bsp::sd_card_present()) {
        return Result::NoCard;
    }
    if (bsp::sd_mount() != ESP_OK) {
        return Result::Failed;
    }
    // No free-space query here: on a large FAT32 card it scans the whole
    // allocation table (about 7 s on a 30 GB card), which would hold up boot.

    DIR *dir = opendir(kUpdateDir);
    if (dir == nullptr) {
        return Result::NothingToDo;
    }
    std::vector<std::string> names;
    while (const dirent *entry = readdir(dir)) {
        if (ends_with_bin(entry->d_name)) {
            names.emplace_back(entry->d_name);
        }
    }
    closedir(dir);
    std::sort(names.begin(), names.end());

    const esp_app_desc_t *running = esp_app_get_description();
    for (const std::string &name : names) {
        const std::string path = std::string(kUpdateDir) + "/" + name;
        FILE *file = std::fopen(path.c_str(), "rb");
        if (file == nullptr) {
            continue;
        }
        esp_app_desc_t desc = {};
        if (!read_description(file, desc) || std::strncmp(desc.project_name, running->project_name,
                                                          sizeof(desc.project_name)) != 0) {
            std::fclose(file);
            ESP_LOGW(kTag, "%s is not a %s image for this chip; setting it aside", name.c_str(), running->project_name);
            set_aside(path, ".rejected");
            continue;
        }
        if (std::memcmp(desc.app_elf_sha256, running->app_elf_sha256, sizeof(desc.app_elf_sha256)) == 0) {
            std::fclose(file);
            ESP_LOGI(kTag, "%s is the build already running; marking it applied", name.c_str());
            set_aside(path, ".applied");
            continue;
        }

        ESP_LOGI(kTag, "installing %s: %s (built %s %s)", name.c_str(), desc.version, desc.date, desc.time);
        if (on_start != nullptr) {
            on_start(desc.version);
        }
        // Pass the real size: OTA_SIZE_UNKNOWN erases the whole 6 MB slot up
        // front, which made each install take 16-18 s on our unit.
        std::fseek(file, 0, SEEK_END);
        const long image_size = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        const esp_partition_t *target = esp_ota_get_next_update_partition(nullptr);
        esp_ota_handle_t handle = 0;
        esp_err_t result = image_size > 0 && static_cast<size_t>(image_size) <= target->size
                               ? esp_ota_begin(target, static_cast<size_t>(image_size), &handle)
                               : ESP_ERR_INVALID_SIZE;
        std::vector<uint8_t> chunk(kChunk);
        size_t written = 0;
        while (result == ESP_OK) {
            const size_t got = std::fread(chunk.data(), 1, chunk.size(), file);
            if (got == 0) {
                break;
            }
            result = esp_ota_write(handle, chunk.data(), got);
            written += got;
        }
        std::fclose(file);
        if (result == ESP_OK) {
            result = esp_ota_end(handle);  // verifies the image, including its SHA-256
        } else {
            esp_ota_abort(handle);
        }
        if (result == ESP_OK) {
            result = esp_ota_set_boot_partition(target);
        }
        if (result != ESP_OK) {
            ESP_LOGE(kTag, "%s failed after %u bytes: %s; setting it aside", name.c_str(),
                     static_cast<unsigned>(written), esp_err_to_name(result));
            set_aside(path, ".rejected");
            return Result::Failed;
        }
        set_aside(path, ".applied");
        ESP_LOGI(kTag, "wrote %u bytes to %s; it boots next and must confirm itself", static_cast<unsigned>(written),
                 target->label);
        return Result::Installed;
    }
    return Result::NothingToDo;
}

}  // namespace pip::update
