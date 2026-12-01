#pragma once

#include <stdint.h>

// M4 <-> M7 contract. Change only with whole-team agreement (see README "Contracts").

enum EventType : uint8_t { MOTION, LIGHT_LEVEL, BUTTON, TIME_TICK, REMOTE_COMMAND };
enum CommandType : uint8_t { LIGHT_SET, SHUTTER_SET, RELAY_SET, TRAFFIC_SET, RGB_SET };

// Bitmask for TRAFFIC_SET Command.value (0..7). Combine with bitwise OR,
// e.g. TRAFFIC_RED | TRAFFIC_YELLOW.
enum TrafficMask : uint8_t {
  TRAFFIC_OFF = 0,
  TRAFFIC_RED = 1 << 0,
  TRAFFIC_YELLOW = 1 << 1,
  TRAFFIC_GREEN = 1 << 2,
  TRAFFIC_ALL = TRAFFIC_RED | TRAFFIC_YELLOW | TRAFFIC_GREEN,
};

// 24-bit packed RGB helpers for RGB_SET Command.value (0x000000..0xFFFFFF).
constexpr int32_t RGB_MAX = 0xFFFFFF;
constexpr int32_t rgbPack(uint8_t r, uint8_t g, uint8_t b) {
  return (static_cast<int32_t>(r) << 16) | (static_cast<int32_t>(g) << 8) | b;
}
constexpr uint8_t rgbRed(int32_t rgb) { return static_cast<uint8_t>((rgb >> 16) & 0xFF); }
constexpr uint8_t rgbGreen(int32_t rgb) { return static_cast<uint8_t>((rgb >> 8) & 0xFF); }
constexpr uint8_t rgbBlue(int32_t rgb) { return static_cast<uint8_t>(rgb & 0xFF); }

// Proposed meaning of the fields per type (to be confirmed by the team):
//   MOTION         room 1..ROOM_COUNT, value 1 = motion detected, 0 = cleared
//   LIGHT_LEVEL    room 1..ROOM_COUNT, value = lux (clamped to INT16_MAX)
//   BUTTON         room = room the button belongs to, value = button id 1..BUTTON_COUNT (sent on press)
//   TIME_TICK      room = weekday (0 = Sun .. 6 = Sat), value = minute of day 0..1439 (from SD2405 RTC on M4)
//   REMOTE_COMMAND created on the M7 only (MQTT); never travels over RPC
// timestamp = millis() of the core that created the event. The two cores have
// different clocks, so cross-core latency must be measured on a single core.
struct Event {
  EventType type;
  uint8_t room;
  int16_t value;
  uint32_t timestamp;
};

// Calendar timestamp shared by the SD2405 RTC driver (M4) and scheduler (M7).
struct DateTime {
  uint16_t year;    // 2000..2099
  uint8_t month;    // 1..12
  uint8_t day;      // 1..31
  uint8_t weekday;  // 0 = Sun, 1 = Mon, ..., 6 = Sat
  uint8_t hour;     // 0..23
  uint8_t minute;   // 0..59
  uint8_t second;   // 0..59

  constexpr int16_t minuteOfDay() const { return static_cast<int16_t>(hour * 60 + minute); }
};

// Returns 0 = Sun .. 6 = Sat for any Gregorian date (Sakamoto's algorithm).
inline uint8_t computeWeekday(uint16_t year, uint8_t month, uint8_t day) {
  static constexpr uint8_t OFFSETS[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (month < 1 || month > 12) return 0;
  if (month < 3) --year;
  return static_cast<uint8_t>((year + year / 4 - year / 100 + year / 400 + OFFSETS[month - 1] + day) % 7);
}

// Sent only M7 -> M4. device = 1-based id within its type (light 1..LIGHT_COUNT, ...).
struct Command {
  CommandType type;
  uint8_t device;
  int32_t value;  // 0-100 (light/shutter/relay), 0-7 (TrafficMask), or 0x000000-0xFFFFFF (RGB_SET)
};
