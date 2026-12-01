#pragma once

#include <messages.h>
#include <stdint.h>

#include "../core/bus_message.h"

// High-level M7 API for controlling 4-pin PWM RGB LEDs.
// Every setter publishes a COMMAND_REQUEST on the event bus so state_manager,
// overrides, M4 execution and MQTT state updates stay in sync.
namespace rgblight {

// Requests an RGB color (0..255 per channel) on 1-based `device`.
bool setRgb(uint8_t device, uint8_t red, uint8_t green, uint8_t blue,
            CommandSource source = CommandSource::RULE);

// Requests a 24-bit packed RGB color (0x000000..0xFFFFFF) on 1-based `device`.
bool setColor(uint8_t device, int32_t rgb, CommandSource source = CommandSource::RULE);

// Turns off all channels (0x000000) on 1-based `device`.
bool off(uint8_t device, CommandSource source = CommandSource::RULE);

// Returns the current 24-bit packed RGB color from state_manager, or -1 if invalid.
int32_t currentColor(uint8_t device);

}  // namespace rgblight
