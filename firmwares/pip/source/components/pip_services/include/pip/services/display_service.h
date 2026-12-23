#pragma once

#include <cstdint>

#include "esp_err.h"
#include "pip/gfx/frame.h"
#include "pip/ui/refresh.h"

// Owns the e-paper panel on its own task (docs/ARCHITECTURE_PLAN.md §3.2-3.3).
// The UI submits finished frames and carries on; a frame submitted while the
// panel is busy replaces any older frame that hasn't been drawn yet, and the
// drawn frame takes the largest refresh hint of everything it replaced.
namespace pip::services {

// Allocates the frame buffers and starts the display task. bsp::display_init()
// must have succeeded first.
esp_err_t display_service_start();

// Copies a 2-bit frame (pip::gfx canvas layout) and queues it for drawing.
// `turn` says how it lies on the screen: a portrait frame is 480×800 (plan
// §3.16). input_at_ms, when non-zero, is when the input behind this frame
// arrived; the display task logs input-to-screen latency from it.
void display_submit(const uint8_t *frame, ui::RefreshHint hint, uint32_t input_at_ms = 0,
                    gfx::Turn turn = gfx::Turn::Landscape);

// The next mono frame is a full refresh.
void display_force_full();

// Waits until everything submitted has been drawn. Returns false on timeout.
bool display_wait_idle(uint32_t timeout_ms);

}  // namespace pip::services
