#pragma once

#include <cstdint>

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace bsp {

struct FuelGaugeReading {
    int percent = 0;               // state of charge, 0-100
    int millivolts = 0;
    // Raw AverageCurrent, negative while discharging. On this unit the gauge is
    // configured in 0.1 mA units (design capacity 7500 for a 750 mAh cell), so
    // divide by 10 for mA (spike F7, docs/PHASE2_LOG.md).
    int average_milliamps = 0;
    // Raw RemainingCapacity, in the same 0.1 units: 7500 is a full 750 mAh cell.
    int remaining = 0;
    float temperature_c = 0.0F;
};

esp_err_t fuel_gauge_init(i2c_master_bus_handle_t bus);
esp_err_t fuel_gauge_read(FuelGaugeReading &reading);

}  // namespace bsp
