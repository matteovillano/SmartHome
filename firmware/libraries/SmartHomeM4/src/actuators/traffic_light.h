#pragma once

#include <messages.h>
#include <stdint.h>

// Traffic-light driver (M4) for 3-LED RYG modules. Executes TRAFFIC_SET commands
// and provides direct pin-level helpers for standalone M4 tests; decides nothing.
namespace trafficlight {

// Configures every R/Y/G pin in TRAFFIC_PINS as OUTPUT and switches all LEDs off.
void begin();

// Applies a TRAFFIC_SET command (value = TrafficMask bitmask 0..7).
// Returns false for unknown device ids or out-of-range masks.
bool apply(const Command& command);

// Sets the exact 3-bit R/Y/G mask (0..TRAFFIC_ALL) on 1-based `device`.
bool setMask(uint8_t device, uint8_t mask);

// Sets each color independently on 1-based `device`.
bool setColors(uint8_t device, bool red, bool yellow, bool green);

// Turns on only `color` (or TRAFFIC_OFF) on 1-based `device`.
bool setSingle(uint8_t device, TrafficMask color);

// Updates one LED without changing the other two on 1-based `device`.
bool setRed(uint8_t device, bool on);
bool setYellow(uint8_t device, bool on);
bool setGreen(uint8_t device, bool on);

// Turns all three LEDs off on 1-based `device`.
bool off(uint8_t device);

// Returns the current bitmask (0..7) for 1-based `device`, or 0 if invalid.
uint8_t getMask(uint8_t device);

}  // namespace trafficlight
