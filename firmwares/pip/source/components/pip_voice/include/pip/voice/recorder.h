#pragma once

#include <cstdint>

#include "esp_err.h"

// The microphone's capture path, as spike F6 measured it (docs/PHASE2_LOG.md):
// PDM on I2S0 (left slot, 1.024 MHz clock) at 16 kHz; a reader task copies
// 32 ms DMA buffers into a 256 KB PSRAM ring; a writer task stages 32 KB
// chunks in internal DMA RAM (the F1 rule) and fsyncs every 2 s, so a reset
// loses at most the last 2 s. The buffers and the I2S channel exist only
// while recording. The SD card must be mounted.
namespace pip::voice {

esp_err_t recorder_init();  // the two tasks and the microphone's power pin
// Starts recording into `path`. False when one is running or the file can't be made.
bool recorder_start(const char *path);
// Stops, then closes the file with its sizes filled in. Returns the bytes of
// audio kept, or 0 on a write error.
uint32_t recorder_stop();
bool recorder_running();
uint32_t recorder_bytes();  // audio captured so far, for the length cap

// A file a reset cut off keeps header sizes of 0: fills them in from its
// length. True when it changed the file.
bool repair(const char *path);

}  // namespace pip::voice
