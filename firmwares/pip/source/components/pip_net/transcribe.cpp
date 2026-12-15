// Sends voice notes to the transcription service (plan §4.1): OpenAI's own
// request, multipart/form-data with the WAV streamed from the card, to the
// user's bridge or to OpenAI. The key travels only in the Authorization
// header, and nothing here logs it, the service's address or the text.
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "internal.h"
#include "pip/net/wire.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr char kBoundary[] = "----pipvoice7d2c19";
constexpr size_t kChunk = 4096;
constexpr int kTimeoutMs = 30000;  // per read or write; the bridge answers in seconds
constexpr size_t kMaxReply = 16 * 1024;
// Reads from the card go through internal DMA-capable RAM: into PSRAM they
// fall back to per-sector copies and run 3.4x slower (spike F1).
uint8_t *s_buffer = nullptr;

esp_http_client_handle_t open_client(const std::string &url, const char *key, esp_http_client_method_t method)
{
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.method = method;
    if (url.rfind("https://", 0) == 0) {
        config.crt_bundle_attach = esp_crt_bundle_attach;  // verified, never an insecure fallback (§3.15)
    }
    config.timeout_ms = kTimeoutMs;
    config.buffer_size = 2048;
    config.buffer_size_tx = 2048;
    config.disable_auto_redirect = true;  // the key goes to this address and nowhere else
    config.user_agent = "Pip (reTerminal Sticky firmware)";
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client != nullptr) {
        char bearer[220];
        std::snprintf(bearer, sizeof(bearer), "Bearer %s", key);
        // The client keeps its own copy until cleanup.
        esp_http_client_set_header(client, "Authorization", bearer);
        wipe(bearer, sizeof(bearer));
    }
    return client;
}

bool send_all(esp_http_client_handle_t client, const void *data, size_t length)
{
    const char *bytes = static_cast<const char *>(data);
    while (length > 0) {
        const int n = esp_http_client_write(client, bytes, static_cast<int>(length));
        if (n <= 0) {
            return false;
        }
        bytes += n;
        length -= static_cast<size_t>(n);
    }
    return true;
}

// The reply after the request went out: its status (0 when none came) and
// body. True when the whole body arrived.
bool read_reply(esp_http_client_handle_t client, int &status, std::string &body)
{
    body.clear();
    if (esp_http_client_fetch_headers(client) < 0) {
        status = 0;
        return false;
    }
    status = esp_http_client_get_status_code(client);
    char chunk[512];
    int n = 0;
    while ((n = esp_http_client_read(client, chunk, sizeof(chunk))) > 0) {
        if (body.size() + static_cast<size_t>(n) > kMaxReply) {
            return false;
        }
        body.append(chunk, static_cast<size_t>(n));
    }
    return n == 0;
}

Sent from_status(int status)
{
    if (status == 401 || status == 403) {
        return Sent::Refused;
    }
    return status == 0 ? Sent::Unreachable : Sent::Failed;
}

}  // namespace

Sent check_service_key(const char *base, const char *key, int &status)
{
    status = 0;
    esp_http_client_handle_t client = open_client(std::string(base) + "/v1/models", key, HTTP_METHOD_GET);
    if (client == nullptr) {
        return Sent::Failed;
    }
    Sent result = Sent::Unreachable;
    const esp_err_t opened = esp_http_client_open(client, 0);
    if (opened == ESP_OK) {
        std::string body;
        const bool whole = read_reply(client, status, body);
        result = status == 200 && whole ? Sent::Done : from_status(status);
    } else {
        ESP_LOGW(kTag, "voice: couldn't reach the transcription service: %s", esp_err_to_name(opened));
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return result;
}

Sent upload_note(const char *base, const char *key, const char *path, const volatile bool *abort, std::string &text,
                 int &status)
{
    text.clear();
    status = 0;
    if (s_buffer == nullptr) {
        s_buffer = static_cast<uint8_t *>(heap_caps_malloc(kChunk, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        if (s_buffer == nullptr) {
            return Sent::Failed;
        }
    }
    const int fd = open(path, O_RDONLY);
    struct stat info = {};
    if (fd < 0 || fstat(fd, &info) != 0) {
        if (fd >= 0) {
            close(fd);
        }
        return Sent::Failed;
    }
    const char *slash = std::strrchr(path, '/');
    const std::string head = multipart_head(kBoundary, transcription_model(base), slash != nullptr ? slash + 1 : path);
    const std::string tail = multipart_tail(kBoundary);
    esp_http_client_handle_t client =
        open_client(std::string(base) + "/v1/audio/transcriptions", key, HTTP_METHOD_POST);
    if (client == nullptr) {
        close(fd);
        return Sent::Failed;
    }
    const std::string content_type = std::string("multipart/form-data; boundary=") + kBoundary;
    esp_http_client_set_header(client, "Content-Type", content_type.c_str());
    const int64_t started = esp_timer_get_time();
    const esp_err_t opened =
        esp_http_client_open(client, static_cast<int>(head.size() + static_cast<size_t>(info.st_size) + tail.size()));
    bool sent = opened == ESP_OK && send_all(client, head.data(), head.size());
    off_t left = info.st_size;
    while (sent && left > 0 && !*abort) {
        const ssize_t got = read(fd, s_buffer, static_cast<size_t>(std::min<off_t>(left, kChunk)));
        sent = got > 0 && send_all(client, s_buffer, static_cast<size_t>(got));
        left -= got > 0 ? got : 0;
    }
    close(fd);  // before waiting for the text: the card may be unmounted for sleep
    sent = sent && left == 0 && send_all(client, tail.data(), tail.size());
    const int64_t uploaded = esp_timer_get_time();

    Sent result = Sent::Unreachable;
    if (*abort) {
        result = Sent::Stopped;
    } else if (opened != ESP_OK) {
        ESP_LOGW(kTag, "voice: couldn't reach the transcription service: %s", esp_err_to_name(opened));
    } else if (!sent) {
        result = Sent::Failed;
        ESP_LOGW(kTag, "voice: sending a note failed");
    } else {
        std::string body;
        const bool whole = read_reply(client, status, body);
        if (status == 200) {
            result = whole && parse_transcript(body, text) ? Sent::Done : Sent::Failed;
        } else {
            result = from_status(status);
        }
        ESP_LOGI(kTag, "voice: %u KB sent in %u ms, answered in %u ms (HTTP %d)",
                 static_cast<unsigned>(info.st_size / 1024), static_cast<unsigned>((uploaded - started) / 1000),
                 static_cast<unsigned>((esp_timer_get_time() - uploaded) / 1000), status);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return result;
}

}  // namespace pip::net
