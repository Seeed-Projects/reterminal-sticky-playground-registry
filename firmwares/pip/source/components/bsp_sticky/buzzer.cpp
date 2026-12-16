#include "bsp_sticky/buzzer.h"

#include <algorithm>
#include <cstring>

#include "bsp_sticky/pins.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace bsp {
namespace {

constexpr char kTag[] = "bsp_buzzer";
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr uint32_t kDutyOn = 256;  // of 1024: 25%
constexpr size_t kMaxTones = 8;

struct Pattern {
    Tone tones[kMaxTones];
    size_t count;
};

QueueHandle_t s_patterns = nullptr;

void set_tone(uint16_t hz)
{
    if (hz == 0) {
        ledc_set_duty(kMode, kChannel, 0);
    } else {
        ledc_set_freq(kMode, kTimer, hz);
        ledc_set_duty(kMode, kChannel, kDutyOn);
    }
    ledc_update_duty(kMode, kChannel);
}

void buzzer_task(void *)
{
    Pattern pattern;
    while (true) {
        if (xQueueReceive(s_patterns, &pattern, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        for (size_t i = 0; i < pattern.count; ++i) {
            set_tone(pattern.tones[i].hz);
            vTaskDelay(pdMS_TO_TICKS(pattern.tones[i].ms));
        }
        set_tone(0);
    }
}

}  // namespace

esp_err_t buzzer_init()
{
    if (s_patterns != nullptr) {
        return ESP_OK;
    }
    ledc_timer_config_t timer = {};
    timer.speed_mode = kMode;
    timer.timer_num = kTimer;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = 2400;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), kTag, "LEDC timer");

    ledc_channel_config_t channel = {};
    channel.gpio_num = pin::kBuzzer;
    channel.speed_mode = kMode;
    channel.channel = kChannel;
    channel.timer_sel = kTimer;
    channel.duty = 0;
    ESP_RETURN_ON_ERROR(ledc_channel_config(&channel), kTag, "LEDC channel");

    s_patterns = xQueueCreate(2, sizeof(Pattern));
    ESP_RETURN_ON_FALSE(s_patterns != nullptr, ESP_ERR_NO_MEM, kTag, "queue");
    ESP_RETURN_ON_FALSE(xTaskCreate(buzzer_task, "buzzer", 2048, nullptr, 3, nullptr) == pdPASS, ESP_ERR_NO_MEM, kTag,
                        "task");
    return ESP_OK;
}

esp_err_t buzzer_play(const Tone *tones, size_t count)
{
    ESP_RETURN_ON_FALSE(s_patterns != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    Pattern pattern = {};
    pattern.count = std::min(count, kMaxTones);
    std::memcpy(pattern.tones, tones, pattern.count * sizeof(Tone));
    return xQueueSend(s_patterns, &pattern, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

}  // namespace bsp
