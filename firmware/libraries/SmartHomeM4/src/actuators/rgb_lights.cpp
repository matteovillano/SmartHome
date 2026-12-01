#include "rgb_lights.h"

#include <Arduino.h>
#include <config.h>

namespace {

int32_t currentColors[RGB_COUNT] = {};

void writeChannel(uint8_t pin, bool activeLow, uint8_t value) {
  // Use analogWrite exclusively so the Mbed PwmOut instance stays valid on the pin.
  analogWrite(pin, activeLow ? static_cast<uint8_t>(255 - value) : value);
}

void writeColor(uint8_t index, int32_t rgb) {
  const RgbLightPins& pins = RGB_PINS[index];
  bool activeLow = RGB_ACTIVE_LOW[index];
  writeChannel(pins.red, activeLow, rgbRed(rgb));
  writeChannel(pins.green, activeLow, rgbGreen(rgb));
  writeChannel(pins.blue, activeLow, rgbBlue(rgb));
  currentColors[index] = rgb;
}

}  // namespace

namespace rgblights {

void begin() {
  for (uint8_t i = 0; i < RGB_COUNT; ++i) {
    writeColor(i, 0);
  }
}

bool apply(const Command& command) {
  if (command.type != RGB_SET || command.device < 1 || command.device > RGB_COUNT) return false;
  if (command.value < 0 || command.value > RGB_MAX) return false;
  writeColor(command.device - 1, command.value);
  return true;
}

bool setRgb(uint8_t device, uint8_t red, uint8_t green, uint8_t blue) {
  return setColor(device, rgbPack(red, green, blue));
}

bool setColor(uint8_t device, int32_t rgb) {
  if (device < 1 || device > RGB_COUNT || rgb < 0 || rgb > RGB_MAX) return false;
  writeColor(device - 1, rgb);
  return true;
}

bool off(uint8_t device) { return setColor(device, 0); }

int32_t getColor(uint8_t device) {
  if (device < 1 || device > RGB_COUNT) return 0;
  return currentColors[device - 1];
}

}  // namespace rgblights
