#include "pip/storage/storage.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include <sys/stat.h>
#include <unistd.h>

#include "esp_check.h"
#include "esp_littlefs.h"
#include "esp_log.h"

namespace pip::storage {
namespace {

constexpr char kTag[] = "storage";
constexpr char kBasePath[] = "/data";
constexpr char kPartition[] = "userdata";
constexpr size_t kMaxRecordBytes = 64 * 1024;

std::string path_of(const char *name, const char *suffix = "")
{
    return std::string(kBasePath) + "/" + name + suffix;
}

std::string read_file(const std::string &path)
{
    FILE *file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return {};
    }
    std::string contents;
    char chunk[512];
    size_t got = 0;
    while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0 && contents.size() < kMaxRecordBytes) {
        contents.append(chunk, got);
    }
    std::fclose(file);
    return contents;
}

bool exists(const std::string &path)
{
    struct stat info = {};
    return stat(path.c_str(), &info) == 0;
}

}  // namespace

esp_err_t mount_userdata()
{
    esp_vfs_littlefs_conf_t config = {};
    config.base_path = kBasePath;
    config.partition_label = kPartition;
    config.format_if_mount_failed = true;
    ESP_RETURN_ON_ERROR(esp_vfs_littlefs_register(&config), kTag, "mount %s", kPartition);
    log_usage();
    return ESP_OK;
}

esp_err_t write_atomic(const char *name, const std::string &contents)
{
    const std::string path = path_of(name);
    const std::string tmp = path_of(name, ".tmp");
    const std::string bak = path_of(name, ".bak");

    FILE *file = std::fopen(tmp.c_str(), "wb");
    ESP_RETURN_ON_FALSE(file != nullptr, ESP_FAIL, kTag, "open %s: %s", tmp.c_str(), std::strerror(errno));
    const bool written = std::fwrite(contents.data(), 1, contents.size(), file) == contents.size();
    const bool flushed = std::fflush(file) == 0 && fsync(fileno(file)) == 0;
    const bool closed = std::fclose(file) == 0;
    ESP_RETURN_ON_FALSE(written && flushed && closed, ESP_FAIL, kTag, "write %s", tmp.c_str());

    if (exists(path)) {
        std::remove(bak.c_str());
        ESP_RETURN_ON_FALSE(std::rename(path.c_str(), bak.c_str()) == 0, ESP_FAIL, kTag, "keep %s as backup: %s",
                            path.c_str(), std::strerror(errno));
    }
    ESP_RETURN_ON_FALSE(std::rename(tmp.c_str(), path.c_str()) == 0, ESP_FAIL, kTag, "commit %s: %s", path.c_str(),
                        std::strerror(errno));
    return ESP_OK;
}

esp_err_t replace(const char *name, const std::string &contents)
{
    ESP_RETURN_ON_ERROR(write_atomic(name, contents), kTag, "replace %s", name);
    std::remove(path_of(name, ".bak").c_str());
    std::remove(path_of(name, ".tmp").c_str());
    return ESP_OK;
}

std::vector<std::string> read_copies(const char *name)
{
    return {read_file(path_of(name)), read_file(path_of(name, ".tmp")), read_file(path_of(name, ".bak"))};
}

esp_err_t append(const char *name, const std::string &text)
{
    const std::string path = path_of(name);
    FILE *file = std::fopen(path.c_str(), "ab");
    ESP_RETURN_ON_FALSE(file != nullptr, ESP_FAIL, kTag, "open %s: %s", path.c_str(), std::strerror(errno));
    const bool written = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    const bool flushed = std::fflush(file) == 0 && fsync(fileno(file)) == 0;
    const bool closed = std::fclose(file) == 0;
    ESP_RETURN_ON_FALSE(written && flushed && closed, ESP_FAIL, kTag, "append %s", path.c_str());
    return ESP_OK;
}

std::string path_for(const char *name)
{
    return path_of(name);
}

void log_usage()
{
    size_t total = 0;
    size_t used = 0;
    if (esp_littlefs_info(kPartition, &total, &used) == ESP_OK) {
        ESP_LOGI(kTag, "%s: %u of %u KB used", kPartition, static_cast<unsigned>(used / 1024),
                 static_cast<unsigned>(total / 1024));
    }
}

}  // namespace pip::storage
