#pragma once

#include <stdint.h>

// Single source of truth for device state on the M7. Executes COMMAND_REQUESTs
// (validate, send to the M4, record) and publishes STATE_CHANGED on the bus.
namespace state {

// Subscribes to the bus. Call in setup().
void begin();

// Current value 0..100 of light `device` (1-based), or -1 if the id is unknown.
int16_t light(uint8_t device);

// Current TrafficMask bitmask 0..7 of traffic light `device` (1-based), or -1 if unknown.
int16_t trafficLight(uint8_t device);

// Current 24-bit packed RGB color (0x000000..0xFFFFFF) of RGB light `device` (1-based),
// or -1 if the id is unknown.
int32_t rgbLight(uint8_t device);

// Latest sensor readings per room (1-based), or -1 if `room` is out of range.
int16_t motion(uint8_t room);
int16_t lightLux(uint8_t room);
bool hasMotion(uint8_t room);
bool hasLightLux(uint8_t room);

// Publishes STATE_CHANGED for every device, e.g. after an MQTT reconnect so the
// broker's retained states are correct again.
void publishAll();

}  // namespace state
