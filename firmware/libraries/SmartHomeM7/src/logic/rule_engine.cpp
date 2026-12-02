#include "rule_engine.h"

#include <Arduino.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "../comms/mqtt_topics.h"
#include "../core/event_bus.h"
#include "../core/state_manager.h"
#include "../storage/routine_store.h"

namespace {

constexpr const char* KEY_RULES = "rules";

ruleengine::Rule activeRules[MAX_RULES];
uint8_t activeCount = 0;
char activeJson[RULES_JSON_MAX_LEN] = "[]";

// --- Zero-heap JSON parser for the rules array (README "Rule format") ---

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

bool parseTriggerEvent(const char* name, EventType& out) {
  if (strcmp(name, "MOTION") == 0) out = MOTION;
  else if (strcmp(name, "LIGHT_LEVEL") == 0) out = LIGHT_LEVEL;
  else if (strcmp(name, "BUTTON") == 0) out = BUTTON;
  else return false;
  return true;
}

bool parseSensorName(const char* name, ruleengine::ConditionSensor& out) {
  if (strcmp(name, "light") == 0) out = ruleengine::ConditionSensor::LIGHT;
  else if (strcmp(name, "motion") == 0) out = ruleengine::ConditionSensor::MOTION;
  else return false;
  return true;
}

bool parseCompareOp(const char* op, ruleengine::CompareOp& out) {
  if (strcmp(op, "<") == 0) out = ruleengine::CompareOp::LT;
  else if (strcmp(op, "<=") == 0) out = ruleengine::CompareOp::LE;
  else if (strcmp(op, "==") == 0) out = ruleengine::CompareOp::EQ;
  else if (strcmp(op, "!=") == 0) out = ruleengine::CompareOp::NE;
  else if (strcmp(op, ">=") == 0) out = ruleengine::CompareOp::GE;
  else if (strcmp(op, ">") == 0) out = ruleengine::CompareOp::GT;
  else return false;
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

bool parseTrigger(Cursor& c, ruleengine::Rule& rule) {
  if (!expectChar(c, '{')) return false;
  bool hasEvent = false, hasRoom = false, hasValue = false;
  long room = 0, val = 0;

  skipWs(c);
  if (*c.p == '}') return false;
  for (;;) {
    char key[16] = {};
    if (!parseString(c, key, sizeof key) || !expectChar(c, ':')) return false;
    if (strcmp(key, "event") == 0) {
      char ev[16] = {};
      if (!parseString(c, ev, sizeof ev) || !parseTriggerEvent(ev, rule.triggerEvent)) return false;
      hasEvent = true;
    } else if (strcmp(key, "room") == 0) {
      if (!parseInt(c, room)) return false;
      hasRoom = true;
    } else if (strcmp(key, "value") == 0) {
      if (!parseInt(c, val)) return false;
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

  if (!hasEvent || !hasRoom) return false;
  if (rule.triggerEvent == BUTTON) {
    if (room < 0 || room > ROOM_COUNT) return false;
  } else {
    if (room < 1 || room > ROOM_COUNT) return false;
  }
  rule.triggerRoom = static_cast<uint8_t>(room);

  // Per README: MOTION trigger without explicit value defaults to motion detected (1).
  if (hasValue) {
    if (val < -32768 || val > 32767) return false;
    rule.hasTriggerValue = true;
    rule.triggerValue = static_cast<int16_t>(val);
  } else if (rule.triggerEvent == MOTION) {
    rule.hasTriggerValue = true;
    rule.triggerValue = 1;
  } else {
    rule.hasTriggerValue = false;
    rule.triggerValue = 0;
  }
  return true;
}

bool parseCondition(Cursor& c, ruleengine::Condition& out) {
  if (!expectChar(c, '{')) return false;
  bool hasSensor = false, hasRoom = false, hasOp = false, hasValue = false;
  long room = 0, val = 0;

  skipWs(c);
  if (*c.p == '}') return false;
  for (;;) {
    char key[16] = {};
    if (!parseString(c, key, sizeof key) || !expectChar(c, ':')) return false;
    if (strcmp(key, "sensor") == 0) {
      char sensorStr[16] = {};
      if (!parseString(c, sensorStr, sizeof sensorStr) || !parseSensorName(sensorStr, out.sensor)) {
        return false;
      }
      hasSensor = true;
    } else if (strcmp(key, "room") == 0) {
      if (!parseInt(c, room)) return false;
      hasRoom = true;
    } else if (strcmp(key, "op") == 0) {
      char opStr[4] = {};
      if (!parseString(c, opStr, sizeof opStr) || !parseCompareOp(opStr, out.op)) return false;
      hasOp = true;
    } else if (strcmp(key, "value") == 0) {
      if (!parseInt(c, val)) return false;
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

  if (!hasSensor || !hasRoom || !hasOp || !hasValue) return false;
  if (room < 1 || room > ROOM_COUNT || val < 0 || val > 32767) return false;
  out.room = static_cast<uint8_t>(room);
  out.value = static_cast<int16_t>(val);
  return true;
}

bool parseConditionsArray(Cursor& c, ruleengine::Condition* conds, uint8_t& condCount) {
  if (!expectChar(c, '[')) return false;
  condCount = 0;
  skipWs(c);
  if (*c.p == ']') {
    ++c.p;
    return true;
  }
  for (;;) {
    if (condCount >= MAX_RULE_CONDITIONS) return false;
    if (!parseCondition(c, conds[condCount])) return false;
    ++condCount;
    skipWs(c);
    if (*c.p == ']') {
      ++c.p;
      return true;
    }
    if (!expectChar(c, ',')) return false;
  }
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
    if (actionCount >= MAX_RULE_ACTIONS) return false;
    // Reject duplicate actions targeting the same device within one rule.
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

bool parseRuleObject(Cursor& c, ruleengine::Rule& out) {
  if (!expectChar(c, '{')) return false;
  out = ruleengine::Rule{};
  out.enabled = true;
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
      if (!parseTrigger(c, out)) return false;
      hasTrigger = true;
    } else if (strcmp(key, "conditions") == 0) {
      if (!parseConditionsArray(c, out.conditions, out.conditionCount)) return false;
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

bool parseAll(const char* json, ruleengine::Rule* out, uint8_t& outCount) {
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
    if (outCount >= MAX_RULES) return false;
    if (!parseRuleObject(c, out[outCount])) return false;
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

bool evaluateCondition(const ruleengine::Condition& cond) {
  int16_t actual = -1;
  switch (cond.sensor) {
    case ruleengine::ConditionSensor::LIGHT:
      actual = state::lightLux(cond.room);
      break;
    case ruleengine::ConditionSensor::MOTION:
      actual = state::motion(cond.room);
      break;
  }
  if (actual < 0) return false;

  switch (cond.op) {
    case ruleengine::CompareOp::LT: return actual < cond.value;
    case ruleengine::CompareOp::LE: return actual <= cond.value;
    case ruleengine::CompareOp::EQ: return actual == cond.value;
    case ruleengine::CompareOp::NE: return actual != cond.value;
    case ruleengine::CompareOp::GE: return actual >= cond.value;
    case ruleengine::CompareOp::GT: return actual > cond.value;
  }
  return false;
}

void onBusMessage(const BusMessage& message) {
  if (message.kind != BusKind::SENSOR_EVENT) return;
  const Event& ev = message.event;
  if (ev.type != MOTION && ev.type != LIGHT_LEVEL && ev.type != BUTTON) return;

  for (uint8_t i = 0; i < activeCount; ++i) {
    const ruleengine::Rule& r = activeRules[i];
    if (!r.enabled || r.triggerEvent != ev.type || r.triggerRoom != ev.room) continue;
    if (r.hasTriggerValue && ev.value != r.triggerValue) continue;

    bool allMet = true;
    for (uint8_t c = 0; c < r.conditionCount; ++c) {
      if (!evaluateCondition(r.conditions[c])) {
        allMet = false;
        break;
      }
    }
    if (!allMet) continue;

    Serial.print("[rules] firing #");
    Serial.print(r.id);
    Serial.print(" \"");
    Serial.print(r.name);
    Serial.print("\" (");
    Serial.print(r.actionCount);
    Serial.println(" actions)");

    for (uint8_t a = 0; a < r.actionCount; ++a) {
      BusMessage req{};
      req.kind = BusKind::COMMAND_REQUEST;
      req.source = CommandSource::RULE;
      req.command = r.actions[a];
      req.createdMs = millis();
      bus::publish(req);
    }
  }
}

}  // namespace

namespace ruleengine {

void begin() {
  bus::subscribe(onBusMessage);
  if (routinestore::begin()) {
    static char stored[RULES_JSON_MAX_LEN];
    if (routinestore::loadKey(KEY_RULES, stored, sizeof stored)) {
      if (applyJson(stored, /*persist=*/false)) {
        Serial.print("[rules] restored ");
        Serial.print(activeCount);
        Serial.println(" rule(s) from QSPI flash");
      } else {
        Serial.println("[rules] stored flash JSON invalid, ignoring");
      }
    }
  }
}

bool applyJson(const char* json, bool persist) {
  if (json == nullptr) return false;
  size_t len = strlen(json);
  if (len == 0 || len >= RULES_JSON_MAX_LEN) return false;

  static Rule parsed[MAX_RULES];
  uint8_t parsedCount = 0;
  if (!parseAll(json, parsed, parsedCount)) return false;

  memcpy(activeRules, parsed, sizeof(Rule) * parsedCount);
  activeCount = parsedCount;
  memcpy(activeJson, json, len + 1);

  if (persist) {
    bool saved = routinestore::saveKey(KEY_RULES, activeJson, len);
    Serial.print("[rules] loaded ");
    Serial.print(activeCount);
    Serial.println(saved ? " rule(s) (saved to flash)" : " rule(s) (RAM only)");
  }
  return true;
}

uint8_t count() { return activeCount; }

const char* currentJson() { return activeJson; }

}  // namespace ruleengine
