#include "pictures.h"

#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "pip/gfx/picture.h"

namespace pip::pictures {
namespace {

using pip::gfx::PictureInfo;
using pip::ui::ImagesScreen;

constexpr char kTag[] = "pictures";
constexpr char kDir[] = "/sdcard/pip/images";
constexpr char kUploadTemp[] = "/sdcard/pip/images/.upload.part";  // hidden from the list
constexpr size_t kChunk = 4096;
constexpr uint32_t kWebWaitMs = 5000;
constexpr size_t kMaxPictures = 200;

// Between the main task and the web server's task: every file in pip/images
// is opened, written or removed only under s_lock.
SemaphoreHandle_t s_lock = nullptr;
bool s_card_ok = false;  // under the lock
// What the phone page's list shows of the shell's choices, under the lock.
bool s_portrait = false;
state::SleepShow s_show = state::SleepShow::Pip;
std::string s_picture;
// A sleep choice made on the phone page, for the main loop; under the lock.
bool s_choice_waiting = false;
state::SleepShow s_choice_show = state::SleepShow::Pip;
std::string s_choice_picture;
std::atomic<bool> s_changed{false};  // pictures came or went

uint8_t *s_pixels = nullptr;  // PSRAM: the picture shown or slept with

struct Lock {
    bool held;
    explicit Lock(TickType_t wait = portMAX_DELAY)
        : held(s_lock != nullptr && xSemaphoreTake(s_lock, wait) == pdTRUE)
    {
    }
    ~Lock()
    {
        if (held) {
            xSemaphoreGive(s_lock);
        }
    }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
};

struct Buffer {
    explicit Buffer(size_t size)
        : data(static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)))
    {
    }
    ~Buffer() { heap_caps_free(data); }
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;
    uint8_t *data;
};

std::string path_of(const std::string &file)
{
    return std::string(kDir) + "/" + file;
}

// A whole picture file: its header, and its pixels into `pixels` (when not
// null) or `whole` (the file as it is). Reads in whole chunks from offset 0
// into internal DMA RAM (plan §3.5's card rules). Under the lock.
bool read_file(const std::string &file, PictureInfo &info, uint8_t *pixels, std::string *whole)
{
    Buffer bounce(kChunk);
    const int fd = bounce.data != nullptr ? ::open(path_of(file).c_str(), O_RDONLY) : -1;
    if (fd < 0) {
        return false;
    }
    bool ok = true;
    size_t done = 0;
    if (whole != nullptr) {
        whole->resize(gfx::kPictureFileBytes);
    }
    while (ok && done < gfx::kPictureFileBytes) {
        const size_t want = std::min(kChunk, gfx::kPictureFileBytes - done);
        size_t got = 0;
        while (got < want) {
            const ssize_t n = ::read(fd, bounce.data + got, want - got);
            if (n <= 0) {
                break;
            }
            got += static_cast<size_t>(n);
        }
        if (got != want) {
            ok = false;
            break;
        }
        if (done == 0 && !gfx::parse_picture_header(bounce.data, got, info)) {
            ok = false;
            break;
        }
        if (whole != nullptr) {
            std::memcpy(whole->data() + done, bounce.data, got);
        }
        if (pixels != nullptr) {
            const size_t skip = done < gfx::kPictureHeaderBytes ? gfx::kPictureHeaderBytes - done : 0;
            std::memcpy(pixels + done + skip - gfx::kPictureHeaderBytes, bounce.data + skip, got - skip);
        }
        done += got;
    }
    ::close(fd);
    return ok;
}

// The pictures in pip/images, by name. Under the lock.
std::vector<ImagesScreen::Entry> list_files()
{
    std::vector<ImagesScreen::Entry> out;
    DIR *dir = opendir(kDir);
    if (dir == nullptr) {
        return out;
    }
    while (dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        struct stat st;
        if (!gfx::is_picture_name(name) || out.size() >= kMaxPictures || stat(path_of(name).c_str(), &st) != 0 ||
            static_cast<size_t>(st.st_size) != gfx::kPictureFileBytes) {
            continue;
        }
        uint8_t header[gfx::kPictureHeaderBytes];
        PictureInfo info;
        FILE *f = std::fopen(path_of(name).c_str(), "rb");
        const bool ok = f != nullptr && std::fread(header, 1, sizeof(header), f) == sizeof(header) &&
                        gfx::parse_picture_header(header, sizeof(header), info);
        if (f != nullptr) {
            std::fclose(f);
        }
        if (ok) {
            out.push_back({name, info.portrait()});
        }
    }
    closedir(dir);
    std::sort(out.begin(), out.end(), [](const ImagesScreen::Entry &a, const ImagesScreen::Entry &b) {
        return strcasecmp(a.file.c_str(), b.file.c_str()) < 0;
    });
    return out;
}

// Only the names in pip/images, sorted as list_files() sorts them, without
// opening each file: for the sleep picture's turn, where a full list of 200
// headers would cost a timer wake seconds. Under the lock (or with nothing
// else running).
std::vector<std::string> list_names()
{
    std::vector<std::string> out;
    DIR *dir = opendir(kDir);
    if (dir == nullptr) {
        return out;
    }
    while (dirent *entry = readdir(dir)) {
        std::string name = entry->d_name;
        if (gfx::is_picture_name(name) && out.size() < kMaxPictures) {
            out.push_back(std::move(name));
        }
    }
    closedir(dir);
    std::sort(out.begin(), out.end(),
              [](const std::string &a, const std::string &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

bool exists(const std::string &file)
{
    struct stat st;
    return stat(path_of(file).c_str(), &st) == 0;
}

}  // namespace

void init()
{
    if (s_lock == nullptr) {
        s_lock = xSemaphoreCreateMutex();
    }
    if (s_pixels == nullptr) {
        s_pixels = static_cast<uint8_t *>(heap_caps_malloc(gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    }
}

void card_ready()
{
    Lock lock;
    s_card_ok = true;
    mkdir(kDir, 0775);
}

void close_for_sleep()
{
    Lock lock;  // waits for a page's write to finish
    s_card_ok = false;
}

void service(pip::ui::Shell &shell, const std::function<bool()> &card)
{
    // What the page's list shows, and a choice it made.
    state::SleepShow show = state::SleepShow::Pip;
    std::string picture;
    bool chosen = false;
    {
        Lock lock;
        const state::ScreenPrefs &prefs = shell.screen();
        s_portrait = prefs.portrait;
        if (s_show != prefs.sleep || s_picture != prefs.picture) {
            s_show = prefs.sleep;
            s_picture = prefs.picture;
        }
        if (s_choice_waiting) {
            s_choice_waiting = false;
            chosen = true;
            show = s_choice_show;
            picture = s_choice_picture;
        }
    }
    if (chosen) {
        shell.set_sleep_choice(show, picture);
        ESP_LOGI(kTag, "sleep screen from the phone page: %s", state::sleep_show_name(show));
    }

    ImagesScreen *images = shell.images();
    ImagesScreen::Request request = shell.take_images_request();
    if (s_changed.exchange(false)) {
        // A sleep picture that went: snoozing Pip again.
        const state::ScreenPrefs &prefs = shell.screen();
        if (!prefs.picture.empty()) {
            Lock lock;
            if (s_card_ok && !exists(prefs.picture)) {
                shell.set_sleep_choice(state::shows_picture(prefs.sleep) ? state::SleepShow::Pip : prefs.sleep, "");
            }
        }
        if (images != nullptr && shell.images_open() && !images->full_screen() && request == ImagesScreen::Request::None) {
            request = ImagesScreen::Request::Scan;
        }
    }
    if (images == nullptr) {
        return;
    }
    switch (request) {
    case ImagesScreen::Request::Scan: {
        if (!card()) {
            images->set_shelf(ImagesScreen::Shelf::NoCard, {});
        } else {
            Lock lock;
            images->set_shelf(ImagesScreen::Shelf::Ready, list_files());
        }
        shell.images_updated(pip::ui::RefreshHint::Page);
        break;
    }
    case ImagesScreen::Request::Show: {
        const std::string *file = images->wanted();
        PictureInfo info;
        bool ok = false;
        if (file != nullptr && s_pixels != nullptr && card()) {
            Lock lock;
            ok = read_file(*file, info, s_pixels, nullptr);
        }
        if (ok) {
            images->shown(s_pixels, info);
        } else {
            images->failed("That picture didn't load. Try sending it again from the phone page.");
        }
        shell.images_updated(ok ? pip::ui::RefreshHint::Picture : pip::ui::RefreshHint::Page);
        break;
    }
    case ImagesScreen::Request::None:
        break;
    }
}

size_t prepare_sleep(pip::ui::Shell &shell, bool advance)
{
    const state::SleepShow show = shell.screen().sleep;
    const std::string chosen = shell.screen().picture;
    shell.set_sleep_picture(nullptr, {});
    if (!state::shows_picture(show) || chosen.empty() || s_pixels == nullptr) {
        return 0;
    }
    Lock lock;
    if (!s_card_ok) {
        ESP_LOGW(kTag, "no card for the sleep picture: snoozing Pip instead");
        return 0;
    }
    const std::vector<std::string> names = list_names();
    PictureInfo info;
    if (advance && names.size() >= 2) {
        const std::string next = state::next_picture(names, chosen);
        if (read_file(next, info, s_pixels, nullptr)) {
            shell.set_sleep_choice(show, next);
            shell.set_sleep_picture(s_pixels, info);
            ESP_LOGI(kTag, "sleep picture: the next of %u", static_cast<unsigned>(names.size()));
            return names.size();
        }
        ESP_LOGW(kTag, "the next sleep picture didn't load: keeping this one");
    }
    if (read_file(chosen, info, s_pixels, nullptr)) {
        shell.set_sleep_picture(s_pixels, info);
    } else {
        ESP_LOGW(kTag, "the sleep picture didn't load: snoozing Pip instead");
    }
    return names.size();
}

std::string load_next(const std::string &current, uint8_t *pixels, PictureInfo &info, size_t &count)
{
    const std::vector<std::string> names = list_names();
    count = names.size();
    std::string file = current;
    // A picture that won't load is skipped, up to three times.
    for (size_t tries = 0; tries < std::min<size_t>(names.size(), 3); ++tries) {
        file = state::next_picture(names, file);
        if (file == current) {
            break;  // round to where it started
        }
        if (read_file(file, info, pixels, nullptr)) {
            return file;
        }
    }
    return std::string();
}

std::string web_list()
{
    std::vector<ImagesScreen::Entry> files;
    bool card = false;
    bool portrait = false;
    state::SleepShow show = state::SleepShow::Pip;
    std::string picture;
    {
        Lock lock(pdMS_TO_TICKS(kWebWaitMs));
        if (!lock.held) {
            return std::string();
        }
        card = s_card_ok;
        portrait = s_portrait;
        show = s_show;
        picture = s_picture;
        if (card) {
            files = list_files();
        }
    }
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "card", card);
    cJSON_AddBoolToObject(root, "portrait", portrait);
    cJSON_AddStringToObject(root, "sleep", state::sleep_show_name(show));
    cJSON_AddStringToObject(root, "picture", picture.c_str());
    cJSON *list = cJSON_AddArrayToObject(root, "pictures");
    for (const ImagesScreen::Entry &entry : files) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "file", entry.file.c_str());
        cJSON_AddNumberToObject(item, "width", entry.portrait ? gfx::kScreenHeight : gfx::kScreenWidth);
        cJSON_AddNumberToObject(item, "height", entry.portrait ? gfx::kScreenWidth : gfx::kScreenHeight);
        cJSON_AddItemToArray(list, item);
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string json = text != nullptr ? text : std::string();
    cJSON_free(text);
    cJSON_Delete(root);
    return json;
}

bool web_upload(const std::string &name, const std::string &bytes, std::string &saved, std::string &problem)
{
    PictureInfo info;
    if (bytes.size() != gfx::kPictureFileBytes ||
        !gfx::parse_picture_header(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), info)) {
        problem = "That isn't a picture from this page. Reload the page and try again.";
        return false;
    }
    saved = gfx::picture_name(name);
    Buffer chunk(kChunk);
    if (chunk.data == nullptr) {
        problem = "Pip is short of memory just now. Try again.";
        return false;
    }
    Lock lock(pdMS_TO_TICKS(kWebWaitMs));
    if (!lock.held || !s_card_ok) {
        problem = lock.held ? "Pip's microSD card isn't in, or isn't ready yet." : "Pip is busy with its card. Try again.";
        return false;
    }
    mkdir(kDir, 0775);
    FILE *f = std::fopen(kUploadTemp, "wb");
    bool ok = f != nullptr;
    if (ok) {
        std::setvbuf(f, nullptr, _IONBF, 0);  // whole chunks straight from internal RAM
        for (size_t at = 0; ok && at < bytes.size(); at += kChunk) {
            const size_t n = std::min(kChunk, bytes.size() - at);
            std::memcpy(chunk.data, bytes.data() + at, n);
            ok = std::fwrite(chunk.data, 1, n, f) == n;
        }
        ok = std::fclose(f) == 0 && ok;
    }
    if (ok) {
        std::remove(path_of(saved).c_str());  // a picture of the same name is replaced
        ok = std::rename(kUploadTemp, path_of(saved).c_str()) == 0;
    }
    if (!ok) {
        std::remove(kUploadTemp);
        problem = "Pip couldn't keep the picture on its card. Is the card full?";
        return false;
    }
    s_changed = true;
    ESP_LOGI(kTag, "a picture arrived from the phone page (%s)", info.portrait() ? "upright" : "sideways");
    return true;
}

bool web_read(const std::string &name, std::string &bytes)
{
    if (!gfx::is_picture_name(name)) {
        return false;
    }
    PictureInfo info;
    Lock lock(pdMS_TO_TICKS(kWebWaitMs));
    return lock.held && s_card_ok && read_file(name, info, nullptr, &bytes);
}

bool web_delete(const std::string &name, std::string &problem)
{
    if (!gfx::is_picture_name(name)) {
        problem = "That isn't a picture on Pip's card.";
        return false;
    }
    Lock lock(pdMS_TO_TICKS(kWebWaitMs));
    if (!lock.held || !s_card_ok) {
        problem = lock.held ? "Pip's microSD card isn't in, or isn't ready yet." : "Pip is busy with its card. Try again.";
        return false;
    }
    if (std::remove(path_of(name).c_str()) != 0) {
        problem = "That picture isn't on Pip's card any more.";
        return false;
    }
    s_changed = true;
    ESP_LOGI(kTag, "a picture was deleted from the phone page");
    return true;
}

bool web_sleep(const std::string &show, const std::string &picture, std::string &problem)
{
    state::SleepShow choice = state::SleepShow::Pip;
    if (!state::sleep_show_from_name(show, choice)) {
        problem = "Pip doesn't know that sleep screen.";
        return false;
    }
    const bool needs_picture = choice == state::SleepShow::Picture || choice == state::SleepShow::PictureWithPip;
    Lock lock(pdMS_TO_TICKS(kWebWaitMs));
    if (!lock.held) {
        problem = "Pip is busy with its card. Try again.";
        return false;
    }
    if (needs_picture && (!gfx::is_picture_name(picture) || !s_card_ok || !exists(picture))) {
        problem = "Choose a picture that's on Pip's card first.";
        return false;
    }
    s_choice_waiting = true;
    s_choice_show = choice;
    s_choice_picture = needs_picture ? picture : s_picture;
    return true;
}

}  // namespace pip::pictures
