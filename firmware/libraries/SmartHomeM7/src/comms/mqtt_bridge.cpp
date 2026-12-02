#include "mqtt_bridge.h"

#include <Arduino.h>
#include <config.h>

#include "../core/event_bus.h"
#include "../core/state_manager.h"
#include "../logic/routines.h"
#include "mqtt_topics.h"
#include "net_link.h"

namespace {

constexpr uint32_t ROUTINES_SYNC_WAIT_MS = 2500;
bool waitingBrokerRoutines = false;
uint32_t connectedAtMs = 0;

void onBusMessage(const BusMessage& message) {
  if (message.kind != BusKind::STATE_CHANGED) return;
  char topic[TOPIC_MAX_LEN];
  if (!formatDeviceTopic(topic, sizeof topic, message.command.type, message.command.device, "state")) return;
  char payload[16];
  if (!formatValue(message.command.type, message.command.value, payload, sizeof payload)) return;
  // Retained: a web app that opens later still gets the current state.
  // While offline the publish is dropped; publishAll() after reconnect fixes it.
  netlink::publish(topic, payload, /*retain=*/true);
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
    waitingBrokerRoutines = true;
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

  // If the broker had no retained routines (e.g. fresh broker), publish what we restored from QSPI flash.
  if (waitingBrokerRoutines && netlink::isOnline() && millis() - connectedAtMs >= ROUTINES_SYNC_WAIT_MS) {
    waitingBrokerRoutines = false;
    if (routines::count() > 0) {
      netlink::publishRoutines(routines::currentJson());
    }
  }
}

}  // namespace mqttbridge
