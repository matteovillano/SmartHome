#pragma once

#include <messages.h>
#include <stddef.h>
#include <stdint.h>

// M7 clock & routine time-source (FR5). Listens for TIME_TICK events produced by
// the SD2405 RTC on the M4 (once per minute) and exposes the current time to the
// rule engine and other M7 modules.
namespace scheduler {

// Subscribes to the event bus. Call in setup() before m4link::begin() so the first
// boot TIME_TICK from the M4 is captured.
void begin();

// True once at least one valid TIME_TICK has arrived from the RTC.
bool hasTime();

// Current weekday (0 = Sun .. 6 = Sat), or 0 if hasTime() is false.
uint8_t weekday();

// Current minute of day (0..1439), or -1 if hasTime() is false.
int16_t minuteOfDay();

// Current hour (0..23) and minute (0..59), or 0 if hasTime() is false.
uint8_t hour();
uint8_t minute();

// Short 3-letter name ("sun".."sat") matching the routine JSON format in README.md.
const char* weekdayName(uint8_t day);

// Writes "HH:MM" (or "--:--" when hasTime() is false) into `out`.
bool formatTime(char* out, size_t outLen);

// Validates `dt` and asks the M4 to write it to the SD2405 RTC.
bool setTime(const DateTime& dt);

}  // namespace scheduler
