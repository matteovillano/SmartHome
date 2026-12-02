#pragma once

#include <config.h>
#include <messages.h>
#include <stddef.h>
#include <stdint.h>

// Scheduled routines engine (FR5, FR9, FR10).
// Loads routines from QSPI flash at boot, updates them from MQTT (home/system/routines),
// and executes matching routines whenever a TIME_TICK arrives on the event bus.
namespace routines {

struct Routine {
  uint16_t id;
  char name[ROUTINE_NAME_MAX_LEN];
  int16_t minuteOfDay;  // 0..1439 ("HH:MM")
  uint8_t daysMask;     // bit 0 = sun .. bit 6 = sat (0x7F = every day)
  bool enabled;
  uint8_t actionCount;
  Command actions[MAX_ROUTINE_ACTIONS];
};

// Initializes QSPI flash storage, loads any saved routines, and subscribes to the event bus.
void begin();

// Parses a JSON array of routines and, if valid, replaces the active table and persists to flash.
// Returns false without modifying active routines if the JSON is malformed.
bool applyJson(const char* json, bool persist = true);

// Number of active routines currently loaded.
uint8_t count();

// Returns the last validated JSON string (empty string if none loaded yet).
const char* currentJson();

}  // namespace routines
