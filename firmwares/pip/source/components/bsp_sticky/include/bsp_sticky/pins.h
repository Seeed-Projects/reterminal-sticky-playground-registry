#pragma once

#include <cstdint>

#include "driver/gpio.h"

// reTerminal Sticky pin map, from Seeed's hardware documentation. It matches the
// dashboard demo; verified on our unit in Phase 0 (docs/PHASE0_BRINGUP.md).
namespace bsp::pin {

// Power latch: both must stay high or the board turns itself off.
inline constexpr gpio_num_t kPowerHold = GPIO_NUM_45;
inline constexpr gpio_num_t kPowerLock = GPIO_NUM_46;

// Buttons are active low. OK is also the power button and the deep-sleep wake source.
inline constexpr gpio_num_t kButtonOk = GPIO_NUM_4;
inline constexpr gpio_num_t kButtonUp = GPIO_NUM_5;
inline constexpr gpio_num_t kButtonDown = GPIO_NUM_6;

// Active low; board_init() drives it low and deep sleep holds it there.
inline constexpr gpio_num_t kChargeEnableN = GPIO_NUM_39;
inline constexpr gpio_num_t kExternalPower = GPIO_NUM_9;

// I2C1: fuel gauge, RTC, SHT40, IMU. GPIO0 is also a strapping pin; never let
// another peripheral claim it (an SPI config with unused pins left at 0 does).
inline constexpr gpio_num_t kSensorScl = GPIO_NUM_0;
inline constexpr gpio_num_t kSensorSda = GPIO_NUM_1;

// I2C0: GT911 touch controller only.
inline constexpr gpio_num_t kTouchScl = GPIO_NUM_2;
inline constexpr gpio_num_t kTouchSda = GPIO_NUM_3;
inline constexpr gpio_num_t kTouchEnable = GPIO_NUM_42;
inline constexpr gpio_num_t kTouchInt = GPIO_NUM_21;
inline constexpr gpio_num_t kTouchReset = GPIO_NUM_41;

inline constexpr gpio_num_t kBuzzer = GPIO_NUM_48;

inline constexpr gpio_num_t kMicClock = GPIO_NUM_19;
inline constexpr gpio_num_t kMicData = GPIO_NUM_20;
inline constexpr gpio_num_t kMicEnable = GPIO_NUM_38;

// SPI2 is shared by the e-paper panel and the microSD card.
inline constexpr gpio_num_t kSpiMosi = GPIO_NUM_14;
inline constexpr gpio_num_t kSpiClock = GPIO_NUM_13;
inline constexpr gpio_num_t kSpiMiso = GPIO_NUM_12;
inline constexpr gpio_num_t kEpdCs = GPIO_NUM_15;
inline constexpr gpio_num_t kEpdDc = GPIO_NUM_16;
inline constexpr gpio_num_t kEpdReset = GPIO_NUM_17;
inline constexpr gpio_num_t kEpdBusy = GPIO_NUM_18;
inline constexpr gpio_num_t kEpdEnable = GPIO_NUM_47;
inline constexpr gpio_num_t kSdCs = GPIO_NUM_8;
inline constexpr gpio_num_t kSdDetect = GPIO_NUM_11;
inline constexpr gpio_num_t kSdEnable = GPIO_NUM_10;

}  // namespace bsp::pin

namespace bsp::i2c_addr {

inline constexpr uint8_t kFuelGauge = 0x55;  // BQ27220
inline constexpr uint8_t kRtc = 0x51;        // PCF8563
inline constexpr uint8_t kSht40 = 0x44;
inline constexpr uint8_t kImu = 0x6A;        // LSM6DS3TR-C
inline constexpr uint8_t kTouch = 0x5D;      // GT911 on I2C0, as selected by the reset sequence
inline constexpr uint8_t kTouchAlt = 0x14;   // GT911 alternate address (INT high at reset)

}  // namespace bsp::i2c_addr
