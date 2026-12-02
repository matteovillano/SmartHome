#include "mqtt_topics.h"

#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

// Room of a device, or 0 if the id is unknown.
uint8_t roomOf(CommandType type, uint8_t device) {
  if (device < 1) return 0;
  switch (type) {
    case LIGHT_SET: return device <= LIGHT_COUNT ? LIGHT_ROOMS[device - 1] : 0;
    case SHUTTER_SET: return device <= SHUTTER_COUNT ? SHUTTER_ROOMS[device - 1] : 0;
    case RELAY_SET: return device <= RELAY_COUNT ? 1 : 0;  // TODO: RELAY_ROOMS in config.h
    case TRAFFIC_SET: return device <= TRAFFIC_COUNT ? TRAFFIC_ROOMS[device - 1] : 0;
    case RGB_SET: return device <= RGB_COUNT ? RGB_ROOMS[device - 1] : 0;
  }
  return 0;
}

const char* kindName(CommandType type) {
  switch (type) {
    case LIGHT_SET: return "light";
    case SHUTTER_SET: return "shutter";
    case RELAY_SET: return "relay";
    case TRAFFIC_SET: return "traffic";
    case RGB_SET: return "rgb";
  }
  return nullptr;
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseHexColor(const char* payload, int32_t& value) {
  const char* p = payload;
  if (*p == '#') ++p;
  int32_t rgb = 0;
  for (int i = 0; i < 6; ++i) {
    int n = hexNibble(p[i]);
    if (n < 0) return false;
    rgb = (rgb << 4) | n;
  }
  if (p[6] != '\0') return false;
  value = rgb;
  return true;
}

}  // namespace

bool formatDeviceTopic(char* out, size_t outLen, CommandType type, uint8_t device, const char* suffix) {
  uint8_t room = roomOf(type, device);
  const char* kind = kindName(type);
  if (room == 0 || kind == nullptr) return false;
  int n = snprintf(out, outLen, "home/room%u/%s%u/%s", room, kind, device, suffix);
  return n > 0 && static_cast<size_t>(n) < outLen;
}

bool formatSensorTopic(char* out, size_t outLen, EventType type, uint8_t room) {
  if (room < 1 || room > ROOM_COUNT) return false;
  const char* sensor = nullptr;
  if (type == MOTION) sensor = "motion";
  else if (type == LIGHT_LEVEL) sensor = "light";
  else return false;
  int n = snprintf(out, outLen, "home/room%u/sensor/%s", room, sensor);
  return n > 0 && static_cast<size_t>(n) < outLen;
}

bool parseSetTopic(const char* topic, CommandType& type, uint8_t& device) {
  unsigned room = 0, id = 0;
  char kind[16] = {};
  int consumed = 0;
  if (sscanf(topic, "home/room%u/%15[a-z]%u/set%n", &room, kind, &id, &consumed) != 3) return false;
  if (topic[consumed] != '\0' || id > 255) return false;

  if (strcmp(kind, "light") == 0) type = LIGHT_SET;
  else if (strcmp(kind, "shutter") == 0) type = SHUTTER_SET;
  else if (strcmp(kind, "relay") == 0) type = RELAY_SET;
  else if (strcmp(kind, "traffic") == 0) type = TRAFFIC_SET;
  else if (strcmp(kind, "rgb") == 0) type = RGB_SET;
  else return false;

  device = static_cast<uint8_t>(id);
  return room != 0 && roomOf(type, device) == room;
}

bool parseLevel(const char* payload, int16_t& value) {
  char* end = nullptr;
  long v = strtol(payload, &end, 10);
  if (end == payload || *end != '\0' || v < 0 || v > 100) return false;
  value = static_cast<int16_t>(v);
  return true;
}

bool parseValue(CommandType type, const char* payload, int32_t& value) {
  if (type == RGB_SET) return parseHexColor(payload, value);
  if (type == TRAFFIC_SET) {
    char* end = nullptr;
    long v = strtol(payload, &end, 10);
    if (end == payload || *end != '\0' || v < 0 || v > TRAFFIC_ALL) return false;
    value = static_cast<int32_t>(v);
    return true;
  }
  int16_t level = 0;
  if (!parseLevel(payload, level)) return false;
  value = level;
  return true;
}

bool formatValue(CommandType type, int32_t value, char* out, size_t outLen) {
  int n = 0;
  if (type == RGB_SET) {
    n = snprintf(out, outLen, "#%06lx", static_cast<unsigned long>(value & RGB_MAX));
  } else {
    n = snprintf(out, outLen, "%ld", static_cast<long>(value));
  }
  return n > 0 && static_cast<size_t>(n) < outLen;
}
