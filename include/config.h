// Compile-time configuration of the helmet firmware.
#pragma once

#include <Arduino.h>

// Shown in the app; compared with firmware.json for updates (F-OTA-7).
constexpr char FIRMWARE_VERSION[] = "0.5.1";
// BLE protocol version (F-BLE-6), see PROTOKOLL.md. Increase on incompatible changes.
constexpr uint8_t PROTOCOL_VERSION = 1;

// ---- LED hardware (F-LED-1) ----
// D3 and D10 are neither strapping nor UART pins on the XIAO ESP32-C3/-C6.
constexpr uint8_t LEFT_HORN_PIN = D3;
constexpr uint8_t RIGHT_HORN_PIN = D10;
constexpr uint16_t N_PHYSICAL = 10;  // physical LEDs per horn, index 0 = base

// Logical LEDs per horn as seen by effects, animations and the app (F-MAP-2, F-MAP-7).
// Must match the mapping table in led_output.cpp (checked by static_assert there).
constexpr uint16_t N_LOGICAL = 10;
// Both horns as one strip in "continuous" mode (F-HORN-3).
constexpr uint16_t N_CONTINUOUS = 2 * N_LOGICAL;

// ---- Brightness (F-LED-4, NF-STROM-2) ----
// Hard upper limit, 128 = 50 %. Global brightness 100 maps to this value.
constexpr uint8_t MAX_BRIGHTNESS = 128;
// Output level (of 255) at global brightness 1, so the lowest step stays visible.
constexpr uint8_t MIN_BRIGHTNESS = 2;
constexpr float BRIGHTNESS_GAMMA = 2.2f;  // F-LED-5

// ---- Timing (F-LED-2, NF-STROM-1) ----
constexpr uint32_t FRAME_MS = 20;  // 50 fps
constexpr uint32_t CPU_FREQ_MHZ = 80;  // lowest frequency that still supports the radio

// ---- Device name (F-PERS-4) ----
constexpr char DEFAULT_NAME[] = "Helm";
// A legacy scan response holds 31 bytes, 2 of them are the name header.
// 20 bytes leave some room and are enough for descriptive names.
constexpr size_t MAX_NAME_LEN = 20;

// ---- Custom animations (F-KEY-5) ----
constexpr uint8_t MAX_ANIMATIONS = 16;
constexpr uint8_t MAX_KEYFRAMES = 64;
constexpr size_t MAX_ANIMATION_NAME_LEN = 20;  // UTF-8 bytes
