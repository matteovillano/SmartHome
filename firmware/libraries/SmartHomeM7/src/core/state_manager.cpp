#include "state_manager.h"

#include <Arduino.h>
#include <config.h>
#include <stdio.h>

#include "../comms/m4_link.h"
#include "event_bus.h"

namespace {

int16_t lightLevels[LIGHT_COUNT] = {};      // the M4 starts with every light off
int16_t trafficMasks[TRAFFIC_COUNT] = {};   // the M4 starts with every traffic light off
int32_t rgbColors[RGB_COUNT] = {};          // the M4 starts with every RGB light off

const char* sourceName(CommandSource source) {
  switch (source) {
    case CommandSource::REMOTE: return "remote";
    case CommandSource::BUTTON: return "button";
    case CommandSource::RULE: return "rule";
    case CommandSource::SCHEDULER: return "scheduler";
  }
  return "?";
}

void publishState(CommandType type, uint8_t device, int32_t value) {
  BusMessage changed{};
  changed.kind = BusKind::STATE_CHANGED;
  changed.command = Command{type, device, value};
  changed.createdMs = millis();
  bus::publish(changed);
}

void logState(const char* kind, uint8_t device, const char* valueText, const BusMessage& message) {
  Serial.print("[state] ");
  Serial.print(kind);
  Serial.print(' ');
  Serial.print(device);
  Serial.print(" -> ");
  Serial.print(valueText);
  Serial.print(" (");
  Serial.print(sourceName(message.source));
  Serial.print(", ");
  Serial.print(millis() - message.createdMs);
  Serial.println(" ms on the bus)");
}

void handleLightCommand(const BusMessage& message) {
  const Command& requested = message.command;
  if (requested.device < 1 || requested.device > LIGHT_COUNT) {
    Serial.println("[state] unknown light id");
    return;
  }
  // TODO (FR7): ask the override manager whether a RULE command is allowed now.
  int16_t value = static_cast<int16_t>(
      constrain(requested.value, static_cast<int32_t>(0), static_cast<int32_t>(100)));
  m4link::sendCommand(Command{LIGHT_SET, requested.device, value});
  lightLevels[requested.device - 1] = value;

  // Always confirm, even if unchanged: the web app waits for this state to clear "pending".
  publishState(LIGHT_SET, requested.device, value);
  char buf[12];
  snprintf(buf, sizeof buf, "%d", value);
  logState("light", requested.device, buf, message);
}

void handleTrafficCommand(const BusMessage& message) {
  const Command& requested = message.command;
  if (requested.device < 1 || requested.device > TRAFFIC_COUNT) {
    Serial.println("[state] unknown traffic light id");
    return;
  }
  if (requested.value < 0 || requested.value > TRAFFIC_ALL) {
    Serial.println("[state] invalid traffic light mask");
    return;
  }
  // TODO (FR7): ask the override manager whether a RULE command is allowed now.
  int16_t mask = static_cast<int16_t>(requested.value);
  m4link::sendCommand(Command{TRAFFIC_SET, requested.device, mask});
  trafficMasks[requested.device - 1] = mask;

  // Always confirm, even if unchanged: the web app waits for this state to clear "pending".
  publishState(TRAFFIC_SET, requested.device, mask);
  char buf[12];
  snprintf(buf, sizeof buf, "%d", mask);
  logState("traffic", requested.device, buf, message);
}

void handleRgbCommand(const BusMessage& message) {
  const Command& requested = message.command;
  if (requested.device < 1 || requested.device > RGB_COUNT) {
    Serial.println("[state] unknown rgb light id");
    return;
  }
  if (requested.value < 0 || requested.value > RGB_MAX) {
    Serial.println("[state] invalid rgb color");
    return;
  }
  // TODO (FR7): ask the override manager whether a RULE command is allowed now.
  int32_t rgb = requested.value;
  m4link::sendCommand(Command{RGB_SET, requested.device, rgb});
  rgbColors[requested.device - 1] = rgb;

  // Always confirm, even if unchanged: the web app waits for this state to clear "pending".
  publishState(RGB_SET, requested.device, rgb);
  char buf[10];
  snprintf(buf, sizeof buf, "#%06lx", static_cast<unsigned long>(rgb));
  logState("rgb", requested.device, buf, message);
}

void handleCommand(const BusMessage& message) {
  switch (message.command.type) {
    case LIGHT_SET:
      handleLightCommand(message);
      break;
    case TRAFFIC_SET:
      handleTrafficCommand(message);
      break;
    case RGB_SET:
      handleRgbCommand(message);
      break;
    case SHUTTER_SET:
    case RELAY_SET:
      Serial.println("[state] command type not supported yet");  // shutters, relay: phase 1
      break;
  }
}

void onBusMessage(const BusMessage& message) {
  switch (message.kind) {
    case BusKind::COMMAND_REQUEST:
      handleCommand(message);
      break;
    case BusKind::SENSOR_EVENT:  // TODO (phase 1): record sensor values
    case BusKind::STATE_CHANGED:
      break;
  }
}

}  // namespace

namespace state {

void begin() { bus::subscribe(onBusMessage); }

int16_t light(uint8_t device) {
  if (device < 1 || device > LIGHT_COUNT) return -1;
  return lightLevels[device - 1];
}

int16_t trafficLight(uint8_t device) {
  if (device < 1 || device > TRAFFIC_COUNT) return -1;
  return trafficMasks[device - 1];
}

int32_t rgbLight(uint8_t device) {
  if (device < 1 || device > RGB_COUNT) return -1;
  return rgbColors[device - 1];
}

void publishAll() {
  for (uint8_t d = 1; d <= LIGHT_COUNT; ++d) publishState(LIGHT_SET, d, lightLevels[d - 1]);
  for (uint8_t d = 1; d <= TRAFFIC_COUNT; ++d) publishState(TRAFFIC_SET, d, trafficMasks[d - 1]);
  for (uint8_t d = 1; d <= RGB_COUNT; ++d) publishState(RGB_SET, d, rgbColors[d - 1]);
}

}  // namespace state
