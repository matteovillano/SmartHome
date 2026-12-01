#include "traffic_light.h"

#include <Arduino.h>
#include <config.h>

namespace {

uint8_t currentMasks[TRAFFIC_COUNT] = {};

void writePin(uint8_t pin, bool activeLow, bool on) {
  digitalWrite(pin, (on != activeLow) ? HIGH : LOW);
}

void writeMask(uint8_t index, uint8_t mask) {
  const TrafficLightPins& pins = TRAFFIC_PINS[index];
  bool activeLow = TRAFFIC_ACTIVE_LOW[index];
  writePin(pins.red, activeLow, (mask & TRAFFIC_RED) != 0);
  writePin(pins.yellow, activeLow, (mask & TRAFFIC_YELLOW) != 0);
  writePin(pins.green, activeLow, (mask & TRAFFIC_GREEN) != 0);
  currentMasks[index] = mask;
}

bool setBit(uint8_t device, TrafficMask bit, bool on) {
  if (device < 1 || device > TRAFFIC_COUNT) return false;
  uint8_t mask = currentMasks[device - 1];
  mask = on ? static_cast<uint8_t>(mask | bit) : static_cast<uint8_t>(mask & ~bit);
  writeMask(device - 1, mask);
  return true;
}

}  // namespace

namespace trafficlight {

void begin() {
  for (uint8_t i = 0; i < TRAFFIC_COUNT; ++i) {
    pinMode(TRAFFIC_PINS[i].red, OUTPUT);
    pinMode(TRAFFIC_PINS[i].yellow, OUTPUT);
    pinMode(TRAFFIC_PINS[i].green, OUTPUT);
    writeMask(i, TRAFFIC_OFF);
  }
}

bool apply(const Command& command) {
  if (command.type != TRAFFIC_SET || command.device < 1 || command.device > TRAFFIC_COUNT) return false;
  if (command.value < 0 || command.value > TRAFFIC_ALL) return false;
  writeMask(command.device - 1, static_cast<uint8_t>(command.value));
  return true;
}

bool setMask(uint8_t device, uint8_t mask) {
  if (device < 1 || device > TRAFFIC_COUNT || mask > TRAFFIC_ALL) return false;
  writeMask(device - 1, mask);
  return true;
}

bool setColors(uint8_t device, bool red, bool yellow, bool green) {
  uint8_t mask = TRAFFIC_OFF;
  if (red) mask |= TRAFFIC_RED;
  if (yellow) mask |= TRAFFIC_YELLOW;
  if (green) mask |= TRAFFIC_GREEN;
  return setMask(device, mask);
}

bool setSingle(uint8_t device, TrafficMask color) { return setMask(device, static_cast<uint8_t>(color)); }

bool setRed(uint8_t device, bool on) { return setBit(device, TRAFFIC_RED, on); }

bool setYellow(uint8_t device, bool on) { return setBit(device, TRAFFIC_YELLOW, on); }

bool setGreen(uint8_t device, bool on) { return setBit(device, TRAFFIC_GREEN, on); }

bool off(uint8_t device) { return setMask(device, TRAFFIC_OFF); }

uint8_t getMask(uint8_t device) {
  if (device < 1 || device > TRAFFIC_COUNT) return TRAFFIC_OFF;
  return currentMasks[device - 1];
}

}  // namespace trafficlight
