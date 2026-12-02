#pragma once

#include <config.h>
#include <messages.h>
#include <stdint.h>

// Rule engine (FR4, FR9, FR10).
// Evaluates user-defined "if trigger + conditions, then actions" rules on every
// SENSOR_EVENT (MOTION, LIGHT_LEVEL, BUTTON) arriving on the M7 event bus.
// Persists rules to QSPI flash (key "rules") and syncs over MQTT (home/system/rules).
namespace ruleengine {

enum class ConditionSensor : uint8_t { LIGHT, MOTION };
enum class CompareOp : uint8_t { LT, LE, EQ, NE, GE, GT };

struct Condition {
  ConditionSensor sensor;
  uint8_t room;
  CompareOp op;
  int16_t value;
};

struct Rule {
  uint16_t id;
  char name[RULE_NAME_MAX_LEN];
  EventType triggerEvent;
  uint8_t triggerRoom;    // 1..ROOM_COUNT (0 allowed for whole-house BUTTON)
  bool hasTriggerValue;   // if true, event.value must equal triggerValue (e.g. MOTION 1 vs 0)
  int16_t triggerValue;
  bool enabled;
  uint8_t conditionCount;
  Condition conditions[MAX_RULE_CONDITIONS];
  uint8_t actionCount;
  Command actions[MAX_RULE_ACTIONS];
};

// Restores saved rules from QSPI flash and subscribes to the event bus.
// Call AFTER state::begin() so sensor values are updated before rules evaluate them.
void begin();

// Parses a JSON array of rules and, if valid, replaces active rules and saves to QSPI flash.
// Returns false without modifying active rules if the JSON is malformed.
bool applyJson(const char* json, bool persist = true);

// Number of active rules currently loaded.
uint8_t count();

// Returns the last validated JSON string.
const char* currentJson();

}  // namespace ruleengine
