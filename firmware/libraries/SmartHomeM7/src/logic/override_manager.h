#pragma once

#include <config.h>
#include <messages.h>
#include <stdint.h>

// Manual override manager (FR7). After a manual command (web app REMOTE or physical BUTTON)
// touches a device, automatic RULE commands for that same device are paused for
// OVERRIDE_DEFAULT_MS so manual control always takes priority.
namespace overrides {

// Starts or refreshes the override window for (type, device).
void recordManual(CommandType type, uint8_t device, uint32_t durationMs = OVERRIDE_DEFAULT_MS);

// True while a manual override is currently active for (type, device).
bool isBlocked(CommandType type, uint8_t device);

// Remaining override time in milliseconds (0 if not blocked).
uint32_t remainingMs(CommandType type, uint8_t device);

// Clears the override for one device or for all devices.
void clear(CommandType type, uint8_t device);
void clearAll();

}  // namespace overrides
