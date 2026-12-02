#pragma once

#include <messages.h>
#include <stdint.h>

// Analog ambient light sensor driver (M4) for DFRobot Gravity v2.1 (DFR0026, 3.3 V).
// Samples periodically without delay() and reports LIGHT_LEVEL events to the M7
// only when the reading changes by at least LIGHT_CHANGE_THRESHOLD_LUX (NFR5).
namespace lightsensor {

// Initializes sensor tracking state (first poll will emit the initial reading).
void begin();

// Reads one sensor (0-based index into LIGHT_SENSOR_PINS) and returns 0..LIGHT_SENSOR_MAX_LUX.
int16_t readLux(uint8_t index);

// Non-blocking millis()-throttled poll for 0-based `index`.
// Returns true and populates `out` (LIGHT_LEVEL) on first read or threshold crossing.
bool pollChange(uint8_t index, Event& out);

}  // namespace lightsensor
