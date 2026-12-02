#pragma once

#include <messages.h>
#include <stddef.h>
#include <stdint.h>

// MQTT topics (README "MQTT topics"). The web app uses the same strings.
constexpr const char* TOPIC_STATUS = "home/system/status";
constexpr const char* TOPIC_RULES = "home/system/rules";
constexpr const char* TOPIC_ROUTINES = "home/system/routines";
constexpr const char* TOPIC_SET_FILTER = "home/+/+/set";

constexpr size_t TOPIC_MAX_LEN = 48;
constexpr size_t PAYLOAD_MAX_LEN = 32;

// Device topics: home/room<R>/<kind><N>/<suffix>, N = id within its type (1-based),
// R = its room from config.h. Example: home/room1/light1/state.
// Writes the topic into `out`; false if the device id is unknown.
bool formatDeviceTopic(char* out, size_t outLen, CommandType type, uint8_t device, const char* suffix);

// Sensor topics: home/room<R>/sensor/<type> (type = "motion" or "light").
bool formatSensorTopic(char* out, size_t outLen, EventType type, uint8_t room);

// Parses home/room<R>/<kind><N>/set. False if malformed, unknown, or R is not the device's room.
bool parseSetTopic(const char* topic, CommandType& type, uint8_t& device);

// Parses a set payload: an integer 0..100 with nothing else. False otherwise.
bool parseLevel(const char* payload, int16_t& value);

// Parses a set payload according to the command type:
//   RGB_SET      -> #RRGGBB or RRGGBB (6 hex digits, packed into 0x000000..0xFFFFFF)
//   TRAFFIC_SET  -> integer 0..7 (TrafficMask)
//   others       -> integer 0..100
bool parseValue(CommandType type, const char* payload, int32_t& value);

// Formats a state payload for MQTT ("#rrggbb" for RGB_SET, decimal integer for others).
bool formatValue(CommandType type, int32_t value, char* out, size_t outLen);
