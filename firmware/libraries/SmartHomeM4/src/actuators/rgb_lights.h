#pragma once

#include <messages.h>
#include <stdint.h>

// RGB LED driver (M4) using hardware PWM (0..255 per channel). Executes RGB_SET
// commands (24-bit packed 0xRRGGBB); decides nothing.
namespace rgblights {

// Initializes PWM on every R/G/B pin in RGB_PINS and switches all RGB LEDs off.
void begin();

// Applies an RGB_SET command (value = 0x000000..0xFFFFFF).
// Returns false for unknown device ids or out-of-range values.
bool apply(const Command& command);

// Sets R, G, B intensities (0..255 each) on 1-based `device`.
bool setRgb(uint8_t device, uint8_t red, uint8_t green, uint8_t blue);

// Sets a 24-bit packed color (0x000000..0xFFFFFF) on 1-based `device`.
bool setColor(uint8_t device, int32_t rgb);

// Turns off all three channels on 1-based `device`.
bool off(uint8_t device);

// Returns the current 24-bit packed color for 1-based `device`, or 0 if invalid.
int32_t getColor(uint8_t device);

}  // namespace rgblights
