#include "mqtt_bridge.h"

#include <Arduino.h>
#include <config.h>
#include <stdio.h>

#include "../core/event_bus.h"
#include "../core/state_manager.h"
#include "../logic/routines.h"
#include "../logic/rule_engine.h"
#include "mqtt_topics.h"
#include "net_link.h"

namespace {

constexpr uint32_t SYNC_WAIT_MS = 2500;
bool waitingBrokerRoutines = false;
bool waitingBrokerRules = false;
uint32_t connectedAtMs = 0;

void publishSensor(EventType type, uint8_t room, int16_t value) {
  char topic[TOPIC_MAX_LEN];
  if (!formatSensorTopic(topic, sizeof topic, type, room)) return;
  char payload[12];
  snprintf(payload, sizeof payload, "%d", value);
  netlink::publish(topic, payload, /*retain=*/true);
}

void onBusMessage(const BusMessage& message) {
  if (message.kind == BusKind::STATE_CHANGED) {
    char topic[TOPIC_MAX_LEN];
    if (!formatDeviceTopic(topic, sizeof topic, message.command.type, message.command.device, "state")) return;
    char payload[16];
    if (!formatValue(message.command.type, message.command.value, payload, sizeof payload)) return;
    // Retained: a web app that opens later still gets the current state.
    // While offline the publish is dropped; publishAll() after reconnect fixes it.
    netlink::publish(topic, payload, /*retain=*/true);
    return;
  }

  if (message.kind == BusKind::SENSOR_EVENT) {
    publishSensor(message.event.type, message.event.room, message.event.value);
  }
}

// Runs in the network thread: only parses and hands over to the thread-safe bus.
void onSetMessage(const char* topic, const char* payload) {
  CommandType type;
  uint8_t device;
  int32_t value;
  if (!parseSetTopic(topic, type, device) || !parseValue(type, payload, value)) {
    netlink::reportError("invalid set message");
    return;
  }
  BusMessage request{};
  request.kind = BusKind::COMMAND_REQUEST;
  request.source = CommandSource::REMOTE;
  request.command = Command{type, device, value};
  request.createdMs = millis();
  bus::publish(request);
}

}  // namespace

namespace mqttbridge {

void begin() {
  bus::subscribe(onBusMessage);
  netlink::setSetHandler(onSetMessage);
}

void loop() {
  if (netlink::takeResyncRequest()) {
    state::publishAll();
    for (uint8_t r = 1; r <= ROOM_COUNT; ++r) {
      if (state::hasLightLux(r)) publishSensor(LIGHT_LEVEL, r, state::lightLux(r));
      if (state::hasMotion(r)) publishSensor(MOTION, r, state::motion(r));
    }
    waitingBrokerRoutines = true;
    waitingBrokerRules = true;
    connectedAtMs = millis();
  }

  static char routinesBuf[ROUTINES_JSON_MAX_LEN];
  if (netlink::takePendingRoutines(routinesBuf, sizeof routinesBuf)) {
    waitingBrokerRoutines = false;
    if (!routines::applyJson(routinesBuf, /*persist=*/true)) {
      Serial.print("[routines] rejected payload: ");
      Serial.println(routinesBuf);
      netlink::reportError("invalid routines payload");
    }
  }

  static char rulesBuf[RULES_JSON_MAX_LEN];
  if (netlink::takePendingRules(rulesBuf, sizeof rulesBuf)) {
    waitingBrokerRules = false;
    if (!ruleengine::applyJson(rulesBuf, /*persist=*/true)) {
      Serial.print("[rules] rejected payload: ");
      Serial.println(rulesBuf);
      netlink::reportError("invalid rules payload");
    }
  }

  // If the broker had no retained config (e.g. fresh broker), publish what we restored from QSPI flash.
  if (netlink::isOnline() && millis() - connectedAtMs >= SYNC_WAIT_MS) {
    if (waitingBrokerRoutines) {
      waitingBrokerRoutines = false;
      if (routines::count() > 0) netlink::publishRoutines(routines::currentJson());
    }
    if (waitingBrokerRules) {
      waitingBrokerRules = false;
      if (ruleengine::count() > 0) netlink::publishRules(ruleengine::currentJson());
    }
  }
}

}  // namespace mqttbridge
