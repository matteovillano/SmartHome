#include "routines.h"

#include <Arduino.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../comms/mqtt_topics.h"
#include "../core/event_bus.h"
#include "../storage/routine_store.h"

namespace {

constexpr uint8_t ALL_DAYS_MASK = 0x7F;

routines::Routine activeRoutines[MAX_ROUTINES];
uint8_t activeCount = 0;
char activeJson[ROUTINES_JSON_MAX_LEN] = "[]";

// Guard against firing twice within the same minute (e.g. after clock reset or duplicate tick).
bool hasFired = false;
uint8_t lastFiredWeekday = 0;
int16_t lastFiredMinute = -1;

// --- Minimal zero-heap JSON parser for the routines array ---

struct Cursor {
  const char* p;
};

void skipWs(Cursor& c) {
  while (*c.p == ' ' || *c.p == '\t' || *c.p == '\r' || *c.p == '\n') ++c.p;
}

bool expectChar(Cursor& c, char ch) {
  skipWs(c);
  if (*c.p != ch) return false;
  ++c.p;
  return true;
}

bool parseString(Cursor& c, char* out, size_t outLen) {
  if (!expectChar(c, '"')) return false;
  size_t n = 0;
  while (*c.p != '\0' && *c.p != '"') {
    char ch = *c.p++;
    if (ch == '\\') {
      if (*c.p == '\0') return false;
      ch = *c.p++;
    }
    if (out != nullptr && n + 1 < outLen) out[n++] = ch;
  }
  if (*c.p != '"') return false;
  ++c.p;
  if (out != nullptr && outLen > 0) out[n] = '\0';
  return true;
}

bool parseInt(Cursor& c, long& out) {
  skipWs(c);
  char* end = nullptr;
  long v = strtol(c.p, &end, 10);
  if (end == c.p) return false;
  c.p = end;
  out = v;
  return true;
}

bool parseBool(Cursor& c, bool& out) {
  skipWs(c);
  if (strncmp(c.p, "true", 4) == 0) {
    c.p += 4;
    out = true;
    return true;
  }
  if (strncmp(c.p, "false", 5) == 0) {
    c.p += 5;
    out = false;
    return true;
  }
  return false;
}

bool skipValue(Cursor& c, int depth = 0) {
  if (depth > 8) return false;
  skipWs(c);
  char ch = *c.p;
  if (ch == '"') return parseString(c, nullptr, 0);
  if (ch == '{') {
    ++c.p;
    skipWs(c);
    if (*c.p == '}') {
      ++c.p;
      return true;
    }
    for (;;) {
      if (!parseString(c, nullptr, 0) || !expectChar(c, ':') || !skipValue(c, depth + 1)) return false;
      skipWs(c);
      if (*c.p == '}') {
        ++c.p;
        return true;
      }
      if (!expectChar(c, ',')) return false;
    }
  }
  if (ch == '[') {
    ++c.p;
    skipWs(c);
    if (*c.p == ']') {
      ++c.p;
      return true;
    }
    for (;;) {
      if (!skipValue(c, depth + 1)) return false;
      skipWs(c);
      if (*c.p == ']') {
        ++c.p;
        return true;
      }
      if (!expectChar(c, ',')) return false;
    }
  }
  if (strncmp(c.p, "true", 4) == 0) {
    c.p += 4;
    return true;
  }
  if (strncmp(c.p, "false", 5) == 0) {
    c.p += 5;
    return true;
  }
  if (strncmp(c.p, "null", 4) == 0) {
    c.p += 4;
    return true;
  }
  long dummy = 0;
  return parseInt(c, dummy);
}

int8_t parseDayBit(const char* name) {
  static constexpr const char* NAMES[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
  char low[4] = {};
  for (int i = 0; i < 3 && name[i] != '\0'; ++i) low[i] = static_cast<char>(tolower(name[i]));
  for (int8_t d = 0; d < 7; ++d) {
    if (strcmp(low, NAMES[d]) == 0) return d;
  }
  return -1;
}

bool parseTimeAt(const char* at, int16_t& minuteOfDay) {
  unsigned hh = 0, mm = 0;
  int consumed = 0;
  if (sscanf(at, "%u:%u%n", &hh, &mm, &consumed) != 2) return false;
  if (at[consumed] != '\0' || hh > 23 || mm > 59) return false;
  minuteOfDay = static_cast<int16_t>(hh * 60 + mm);
  return true;
}

bool parseCommandType(const char* name, CommandType& type) {
  if (strcmp(name, "LIGHT_SET") == 0) type = LIGHT_SET;
  else if (strcmp(name, "TRAFFIC_SET") == 0) type = TRAFFIC_SET;
  else if (strcmp(name, "RGB_SET") == 0) type = RGB_SET;
  else if (strcmp(name, "SHUTTER_SET") == 0) type = SHUTTER_SET;
  else if (strcmp(name, "RELAY_SET") == 0) type = RELAY_SET;
  else return false;
  return true;
}

bool isValidAction(const Command& cmd) {
  if (cmd.device < 1) return false;
  switch (cmd.type) {
    case LIGHT_SET: return cmd.device <= LIGHT_COUNT && cmd.value >= 0 && cmd.value <= 100;
    case TRAFFIC_SET: return cmd.device <= TRAFFIC_COUNT && cmd.value >= 0 && cmd.value <= TRAFFIC_ALL;
    case RGB_SET: return cmd.device <= RGB_COUNT && cmd.value >= 0 && cmd.value <= RGB_MAX;
    case SHUTTER_SET: return cmd.device <= SHUTTER_COUNT && cmd.value >= 0 && cmd.value <= 100;
    case RELAY_SET: return cmd.device <= RELAY_COUNT && cmd.value >= 0 && cmd.value <= 100;
  }
  return false;
}

bool parseDaysArray(Cursor& c, uint8_t& daysMask) {
  if (!expectChar(c, '[')) return false;
  daysMask = 0;
  skipWs(c);
  if (*c.p == ']') {
    ++c.p;
    daysMask = ALL_DAYS_MASK;
    return true;
  }
  for (;;) {
    char day[8] = {};
    if (!parseString(c, day, sizeof day)) return false;
    int8_t bit = parseDayBit(day);
    if (bit < 0) return false;
    daysMask = static_cast<uint8_t>(daysMask | (1u << bit));
    skipWs(c);
    if (*c.p == ']') {
      ++c.p;
      return true;
    }
    if (!expectChar(c, ',')) return false;
  }
}

bool parseTrigger(Cursor& c, int16_t& minuteOfDay, uint8_t& daysMask) {
  if (!expectChar(c, '{')) return false;
  bool isTime = false;
  bool hasAt = false;
  bool hasDays = false;
  daysMask = ALL_DAYS_MASK;

  skipWs(c);
  if (*c.p == '}') return false;
  for (;;) {
    char key[16] = {};
    if (!parseString(c, key, sizeof key) || !expectChar(c, ':')) return false;
    if (strcmp(key, "event") == 0) {
      char ev[16] = {};
      if (!parseString(c, ev, sizeof ev)) return false;
      isTime = (strcmp(ev, "TIME") == 0);
    } else if (strcmp(key, "at") == 0) {
      char at[12] = {};
      if (!parseString(c, at, sizeof at) || !parseTimeAt(at, minuteOfDay)) return false;
      hasAt = true;
    } else if (strcmp(key, "days") == 0) {
      if (!parseDaysArray(c, daysMask)) return false;
      hasDays = true;
    } else {
      if (!skipValue(c)) return false;
    }
    skipWs(c);
    if (*c.p == '}') {
      ++c.p;
      break;
    }
    if (!expectChar(c, ',')) return false;
  }
  if (!hasDays) daysMask = ALL_DAYS_MASK;
  return isTime && hasAt;
}

bool parseAction(Cursor& c, Command& out) {
  if (!expectChar(c, '{')) return false;
  bool hasType = false, hasDevice = false, hasValue = false;
  CommandType type = LIGHT_SET;
  long device = 0;
  char rawValueStr[16] = {};
  bool valueIsString = false;
  long rawValueNum = 0;

  skipWs(c);
  if (*c.p == '}') return false;
  for (;;) {
    char key[16] = {};
    if (!parseString(c, key, sizeof key) || !expectChar(c, ':')) return false;
    if (strcmp(key, "type") == 0) {
      char typeStr[16] = {};
      if (!parseString(c, typeStr, sizeof typeStr) || !parseCommandType(typeStr, type)) return false;
      hasType = true;
    } else if (strcmp(key, "device") == 0) {
      if (!parseInt(c, device)) return false;
      hasDevice = true;
    } else if (strcmp(key, "value") == 0) {
      skipWs(c);
      if (*c.p == '"') {
        if (!parseString(c, rawValueStr, sizeof rawValueStr)) return false;
        valueIsString = true;
      } else {
        if (!parseInt(c, rawValueNum)) return false;
        valueIsString = false;
      }
      hasValue = true;
    } else {
      if (!skipValue(c)) return false;
    }
    skipWs(c);
    if (*c.p == '}') {
      ++c.p;
      break;
    }
    if (!expectChar(c, ',')) return false;
  }

  if (!hasType || !hasDevice || !hasValue || device < 1 || device > 255) return false;
  int32_t parsedValue = 0;
  if (valueIsString) {
    if (!parseValue(type, rawValueStr, parsedValue)) return false;
  } else {
    parsedValue = static_cast<int32_t>(rawValueNum);
  }
  out = Command{type, static_cast<uint8_t>(device), parsedValue};
  return isValidAction(out);
}

bool parseActionsArray(Cursor& c, Command* actions, uint8_t& actionCount) {
  if (!expectChar(c, '[')) return false;
  actionCount = 0;
  skipWs(c);
  if (*c.p == ']') {
    ++c.p;
    return true;
  }
  for (;;) {
    Command cmd{};
    if (!parseAction(c, cmd)) return false;
    if (actionCount >= MAX_ROUTINE_ACTIONS) return false;
    // Reject duplicate actions targeting the same device within one routine.
    for (uint8_t i = 0; i < actionCount; ++i) {
      if (actions[i].type == cmd.type && actions[i].device == cmd.device) return false;
    }
    actions[actionCount++] = cmd;
    skipWs(c);
    if (*c.p == ']') {
      ++c.p;
      return true;
    }
    if (!expectChar(c, ',')) return false;
  }
}

bool parseRoutineObject(Cursor& c, routines::Routine& out) {
  if (!expectChar(c, '{')) return false;
  out = routines::Routine{};
  out.enabled = true;
  out.daysMask = ALL_DAYS_MASK;
  bool hasTrigger = false;

  skipWs(c);
  if (*c.p == '}') return false;
  for (;;) {
    char key[16] = {};
    if (!parseString(c, key, sizeof key) || !expectChar(c, ':')) return false;
    if (strcmp(key, "id") == 0) {
      long id = 0;
      if (!parseInt(c, id) || id < 0 || id > 65535) return false;
      out.id = static_cast<uint16_t>(id);
    } else if (strcmp(key, "name") == 0) {
      if (!parseString(c, out.name, sizeof out.name)) return false;
    } else if (strcmp(key, "trigger") == 0) {
      if (!parseTrigger(c, out.minuteOfDay, out.daysMask)) return false;
      hasTrigger = true;
    } else if (strcmp(key, "actions") == 0) {
      if (!parseActionsArray(c, out.actions, out.actionCount)) return false;
    } else if (strcmp(key, "enabled") == 0) {
      if (!parseBool(c, out.enabled)) return false;
    } else {
      if (!skipValue(c)) return false;
    }
    skipWs(c);
    if (*c.p == '}') {
      ++c.p;
      break;
    }
    if (!expectChar(c, ',')) return false;
  }
  return hasTrigger && out.actionCount > 0;
}

bool parseAll(const char* json, routines::Routine* out, uint8_t& outCount) {
  Cursor c{json};
  outCount = 0;
  if (!expectChar(c, '[')) return false;
  skipWs(c);
  if (*c.p == ']') {
    ++c.p;
    skipWs(c);
    return *c.p == '\0';
  }
  for (;;) {
    if (outCount >= MAX_ROUTINES) return false;
    if (!parseRoutineObject(c, out[outCount])) return false;
    ++outCount;
    skipWs(c);
    if (*c.p == ']') {
      ++c.p;
      skipWs(c);
      return *c.p == '\0';
    }
    if (!expectChar(c, ',')) return false;
  }
}

void onBusMessage(const BusMessage& message) {
  if (message.kind != BusKind::SENSOR_EVENT || message.event.type != TIME_TICK) return;
  uint8_t weekday = message.event.room;
  int16_t minute = message.event.value;
  if (weekday > 6 || minute < 0 || minute >= 1440) return;

  if (hasFired && weekday == lastFiredWeekday && minute == lastFiredMinute) return;
  hasFired = true;
  lastFiredWeekday = weekday;
  lastFiredMinute = minute;

  uint8_t dayBit = static_cast<uint8_t>(1u << weekday);
  for (uint8_t i = 0; i < activeCount; ++i) {
    const routines::Routine& r = activeRoutines[i];
    if (!r.enabled || r.minuteOfDay != minute || (r.daysMask & dayBit) == 0) continue;

    Serial.print("[routines] firing #");
    Serial.print(r.id);
    Serial.print(" \"");
    Serial.print(r.name);
    Serial.print("\" (");
    Serial.print(r.actionCount);
    Serial.println(" actions)");

    for (uint8_t a = 0; a < r.actionCount; ++a) {
      BusMessage req{};
      req.kind = BusKind::COMMAND_REQUEST;
      req.source = CommandSource::SCHEDULER;
      req.command = r.actions[a];
      req.createdMs = millis();
      bus::publish(req);
    }
  }
}

}  // namespace

namespace routines {

void begin() {
  bus::subscribe(onBusMessage);
  if (routinestore::begin()) {
    static char stored[ROUTINES_JSON_MAX_LEN];
    if (routinestore::load(stored, sizeof stored)) {
      if (applyJson(stored, /*persist=*/false)) {
        Serial.print("[routines] restored ");
        Serial.print(activeCount);
        Serial.println(" routine(s) from QSPI flash");
      } else {
        Serial.println("[routines] stored flash JSON invalid, ignoring");
      }
    }
  }
}

bool applyJson(const char* json, bool persist) {
  if (json == nullptr) return false;
  size_t len = strlen(json);
  if (len == 0 || len >= ROUTINES_JSON_MAX_LEN) return false;

  static Routine parsed[MAX_ROUTINES];
  uint8_t parsedCount = 0;
  if (!parseAll(json, parsed, parsedCount)) return false;

  memcpy(activeRoutines, parsed, sizeof(Routine) * parsedCount);
  activeCount = parsedCount;
  memcpy(activeJson, json, len + 1);

  if (persist) {
    bool saved = routinestore::save(activeJson, len);
    Serial.print("[routines] loaded ");
    Serial.print(activeCount);
    Serial.println(saved ? " routine(s) (saved to flash)" : " routine(s) (RAM only)");
  }
  return true;
}

uint8_t count() { return activeCount; }

const char* currentJson() { return activeJson; }

}  // namespace routines
