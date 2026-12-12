#pragma once
#include <Arduino.h>
#include <driver/twai.h>

namespace Config {
constexpr char ssid[] = "ESP32-Pneu";
constexpr char password[] = "PneuBoard-27";
constexpr uint8_t valves[] = {1, 2, 4, 5, 6, 7, 12, 13, 14, 15, 16, 21};
constexpr uint8_t gates[] = {8, 9, 10, 11};
constexpr uint8_t gateActive = LOW;
constexpr uint8_t rgbPin = 48;  // DevKitC-1 v1.0: 48, v1.1: 38
constexpr uint8_t blueBrightness = 32;
constexpr uint32_t debounceMs = 5;
constexpr uint32_t maxPulseMs = 10000;
constexpr gpio_num_t canTx = GPIO_NUM_17, canRx = GPIO_NUM_18;
inline twai_timing_config_t canTiming() { return TWAI_TIMING_CONFIG_500KBITS(); }
}
