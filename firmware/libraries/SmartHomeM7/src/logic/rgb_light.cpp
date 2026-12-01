#include "rgb_light.h"

#include <Arduino.h>
#include <config.h>

#include "../core/event_bus.h"
#include "../core/state_manager.h"

namespace rgblight {

bool setRgb(uint8_t device, uint8_t red, uint8_t green, uint8_t blue, CommandSource source) {
  return setColor(device, rgbPack(red, green, blue), source);
}

bool setColor(uint8_t device, int32_t rgb, CommandSource source) {
  if (device < 1 || device > RGB_COUNT || rgb < 0 || rgb > RGB_MAX) return false;
  BusMessage request{};
  request.kind = BusKind::COMMAND_REQUEST;
  request.source = source;
  request.command = Command{RGB_SET, device, rgb};
  request.createdMs = millis();
  return bus::publish(request);
}

bool off(uint8_t device, CommandSource source) { return setColor(device, 0, source); }

int32_t currentColor(uint8_t device) { return state::rgbLight(device); }

}  // namespace rgblight
