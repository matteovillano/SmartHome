#pragma once

#include <Arduino.h>
#include <stdint.h>

// Single place for rooms, devices, pins and thresholds (no hardcoded values elsewhere).
// PIN ASSIGNMENTS ARE PLACEHOLDERS until the mock-up wiring is fixed (role A).
// Servos and dimmable LEDs need PWM-capable pins; check the breakout pinout.

constexpr uint8_t ROOM_COUNT = 3;

// Sensors: PIR (placeholder) and analog ambient light sensors (DFRobot Gravity v2.1 DFR0026, 3.3 V).
constexpr uint8_t PIR_PINS[ROOM_COUNT] = {D7, D8, D9};
constexpr uint8_t LIGHT_SENSOR_COUNT = 1;
constexpr uint8_t LIGHT_SENSOR_PINS[LIGHT_SENSOR_COUNT] = {A0};
constexpr uint8_t LIGHT_SENSOR_ROOMS[LIGHT_SENSOR_COUNT] = {1};
constexpr int16_t LIGHT_SENSOR_MAX_LUX = 1000;  // 10-bit ADC 0..1023 mapped to 0..1000 lux
constexpr uint8_t LIGHT_SENSOR_I2C_ADDR[ROOM_COUNT] = {0x23, 0x5C, 0x23};  // reserved if I2C sensors are added later

// Buttons, index = button id - 1.
constexpr uint8_t BUTTON_COUNT = 4;
constexpr uint8_t BUTTON_PINS[BUTTON_COUNT] = {D10, D11, D12, D13};
constexpr uint8_t BUTTON_ROOMS[BUTTON_COUNT] = {1, 2, 3, 0};  // 0 = whole house

// Actuators, index = device id - 1.
// Light 1 = onboard green LED (active LOW); Light 2 = red 2-pin LED on D6;
// Light 3 = small clear/white 2-pin LED on D7.
constexpr uint8_t LIGHT_COUNT = 3;
constexpr uint8_t LIGHT_PINS[LIGHT_COUNT] = {LEDG, D6, D7};
constexpr bool LIGHT_ACTIVE_LOW[LIGHT_COUNT] = {true, false, false};
constexpr uint8_t LIGHT_ROOMS[LIGHT_COUNT] = {1, 1, 1};

// Traffic-light modules (3-LED RYG), index = device id - 1.
// Pins are placeholders until the wiring is fixed (3.3 V logic, active HIGH by default).
struct TrafficLightPins {
  uint8_t red;
  uint8_t yellow;
  uint8_t green;
};
constexpr uint8_t TRAFFIC_COUNT = 1;
constexpr TrafficLightPins TRAFFIC_PINS[TRAFFIC_COUNT] = {{D3, D4, D5}};
constexpr bool TRAFFIC_ACTIVE_LOW[TRAFFIC_COUNT] = {false};
constexpr uint8_t TRAFFIC_ROOMS[TRAFFIC_COUNT] = {1};

// RGB LEDs (4-pin, PWM on R/G/B), index = device id - 1.
// D0/D1/D2 are hardware PWM pins on the Portenta H7 MKR header (common cathode = active HIGH).
// Note: SHUTTER_PINS / PIR_PINS below still hold uninitialized placeholders for later phases.
struct RgbLightPins {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};
constexpr uint8_t RGB_COUNT = 1;
constexpr RgbLightPins RGB_PINS[RGB_COUNT] = {{D0, D1, D2}};
constexpr bool RGB_ACTIVE_LOW[RGB_COUNT] = {false};
constexpr uint8_t RGB_ROOMS[RGB_COUNT] = {1};

constexpr uint8_t SHUTTER_COUNT = 3;
constexpr uint8_t SHUTTER_PINS[SHUTTER_COUNT] = {D0, D1, D2};
constexpr uint8_t SHUTTER_ROOMS[SHUTTER_COUNT] = {1, 2, 3};
constexpr uint8_t SERVO_CLOSED_DEG = 0;  // hardware limits, enforced on the M4
constexpr uint8_t SERVO_OPEN_DEG = 180;

constexpr uint8_t RELAY_COUNT = 1;
constexpr uint8_t RELAY_PINS[RELAY_COUNT] = {A1};

constexpr uint8_t OLED_I2C_ADDR = 0x3C;
constexpr uint8_t RTC_I2C_ADDR = 0x32;  // SD2405AL RTC on Wire (D11=SDA, D12=SCL, 3.3 V)

// Event filtering on the M4: only changes are reported (NFR5).
constexpr uint32_t LIGHT_SAMPLE_PERIOD_MS = 500;
constexpr int16_t LIGHT_CHANGE_THRESHOLD_LUX = 15;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
constexpr uint32_t PIR_CLEAR_AFTER_MS = 30000;
constexpr uint32_t RTC_POLL_PERIOD_MS = 1000;
constexpr uint32_t RTC_RETRY_PERIOD_MS = 10000;

// M7 logic.
constexpr uint32_t OVERRIDE_DEFAULT_MS = 15UL * 60UL * 1000UL;
constexpr uint8_t MAX_ROUTINES = 12;
constexpr uint8_t MAX_ROUTINE_ACTIONS = 16;
constexpr size_t ROUTINE_NAME_MAX_LEN = 32;
constexpr size_t ROUTINES_JSON_MAX_LEN = 4096;

constexpr uint8_t MAX_RULES = 12;
constexpr uint8_t MAX_RULE_CONDITIONS = 4;
constexpr uint8_t MAX_RULE_ACTIONS = 16;
constexpr size_t RULE_NAME_MAX_LEN = 32;
constexpr size_t RULES_JSON_MAX_LEN = 4096;

// Dedicated 64 KB slice in QSPI flash (14 MB..14.064 MB), outside WiFi/OTA/KVStore/User partitions.
constexpr uint32_t QSPI_STORE_OFFSET = 14UL * 1024UL * 1024UL;
constexpr uint32_t QSPI_STORE_SIZE = 64UL * 1024UL;

// Queue sizes (static allocation).
constexpr uint8_t EVENT_QUEUE_SIZE = 32;    // on the M7
constexpr uint8_t COMMAND_QUEUE_SIZE = 16;  // on the M4
constexpr uint8_t BUS_QUEUE_SIZE = 32;      // M7 event bus
constexpr uint8_t BUS_MAX_SUBSCRIBERS = 8;
constexpr uint8_t MQTT_OUT_QUEUE_SIZE = 16; // M7 -> network thread

constexpr unsigned long SERIAL_BAUD = 115200;

// Firmware version reported in home/system/status.
constexpr const char* FW_VERSION = "0.1.0";

// Network (M7). The network runs in its own thread so WiFi/MQTT reconnects,
// which block for seconds, never stall the logic loop (NFR1, NFR3).
constexpr const char* MQTT_CLIENT_ID = "shb-board";
constexpr uint32_t MQTT_KEEPALIVE_MS = 15000;          // broker marks the board offline ~1.5x this after a crash
constexpr uint32_t NET_RETRY_MS = 5000;                // wait between WiFi/MQTT connection attempts
constexpr uint32_t NET_POLL_MS = 10;                   // network thread period
constexpr uint32_t STATUS_HEARTBEAT_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t NET_THREAD_STACK_BYTES = 8192;
