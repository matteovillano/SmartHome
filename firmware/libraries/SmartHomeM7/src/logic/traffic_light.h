#pragma once

#include <messages.h>
#include <stdint.h>

#include "../core/bus_message.h"

// High-level M7 API for controlling 3-LED RYG traffic-light modules.
// Every setter publishes a COMMAND_REQUEST on the event bus so state_manager,
// overrides, M4 execution and MQTT state updates all stay in sync.
namespace traffic {

// Requests an exact R/Y/G bitmask (0..TRAFFIC_ALL, e.g. TRAFFIC_RED | TRAFFIC_YELLOW).
bool setMask(uint8_t device, uint8_t mask, CommandSource source = CommandSource::RULE);

// Requests explicit on/off states for each color.
bool setColors(uint8_t device, bool red, bool yellow, bool green,
               CommandSource source = CommandSource::RULE);

// Turns on only `color` (or TRAFFIC_OFF) and turns the other two off.
bool setSingle(uint8_t device, TrafficMask color, CommandSource source = CommandSource::RULE);

// Turns one color on or off while preserving the other two from current state.
bool setRed(uint8_t device, bool on, CommandSource source = CommandSource::RULE);
bool setYellow(uint8_t device, bool on, CommandSource source = CommandSource::RULE);
bool setGreen(uint8_t device, bool on, CommandSource source = CommandSource::RULE);

// Toggles one or more bits in the current mask (e.g. TRAFFIC_RED).
bool toggle(uint8_t device, TrafficMask bits, CommandSource source = CommandSource::RULE);

// Turns all three LEDs off.
bool off(uint8_t device, CommandSource source = CommandSource::RULE);

// Returns the current bitmask (0..7) from state_manager, or -1 if `device` is invalid.
int16_t currentMask(uint8_t device);

}  // namespace traffic
