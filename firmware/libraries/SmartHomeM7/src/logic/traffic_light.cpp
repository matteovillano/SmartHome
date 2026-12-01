#include "traffic_light.h"

#include <Arduino.h>
#include <config.h>

#include "../core/event_bus.h"
#include "../core/state_manager.h"

namespace {

bool setBit(uint8_t device, TrafficMask bit, bool on, CommandSource source) {
  int16_t current = state::trafficLight(device);
  if (current < 0) return false;
  uint8_t mask = static_cast<uint8_t>(current);
  mask = on ? static_cast<uint8_t>(mask | bit) : static_cast<uint8_t>(mask & ~bit);
  return traffic::setMask(device, mask, source);
}

}  // namespace

namespace traffic {

bool setMask(uint8_t device, uint8_t mask, CommandSource source) {
  if (device < 1 || device > TRAFFIC_COUNT || mask > TRAFFIC_ALL) return false;
  BusMessage request{};
  request.kind = BusKind::COMMAND_REQUEST;
  request.source = source;
  request.command = Command{TRAFFIC_SET, device, static_cast<int16_t>(mask)};
  request.createdMs = millis();
  return bus::publish(request);
}

bool setColors(uint8_t device, bool red, bool yellow, bool green, CommandSource source) {
  uint8_t mask = TRAFFIC_OFF;
  if (red) mask |= TRAFFIC_RED;
  if (yellow) mask |= TRAFFIC_YELLOW;
  if (green) mask |= TRAFFIC_GREEN;
  return setMask(device, mask, source);
}

bool setSingle(uint8_t device, TrafficMask color, CommandSource source) {
  return setMask(device, static_cast<uint8_t>(color), source);
}

bool setRed(uint8_t device, bool on, CommandSource source) { return setBit(device, TRAFFIC_RED, on, source); }

bool setYellow(uint8_t device, bool on, CommandSource source) {
  return setBit(device, TRAFFIC_YELLOW, on, source);
}

bool setGreen(uint8_t device, bool on, CommandSource source) {
  return setBit(device, TRAFFIC_GREEN, on, source);
}

bool toggle(uint8_t device, TrafficMask bits, CommandSource source) {
  int16_t current = state::trafficLight(device);
  if (current < 0) return false;
  uint8_t next = static_cast<uint8_t>(current ^ (bits & TRAFFIC_ALL));
  return setMask(device, next, source);
}

bool off(uint8_t device, CommandSource source) { return setMask(device, TRAFFIC_OFF, source); }

int16_t currentMask(uint8_t device) { return state::trafficLight(device); }

}  // namespace traffic
