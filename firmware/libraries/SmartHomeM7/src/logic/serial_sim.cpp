#include "serial_sim.h"

#include <Arduino.h>
#include <config.h>
#include <messages.h>
#include <stdio.h>
#include <string.h>

#include "../core/event_bus.h"
#include "override_manager.h"

namespace {

constexpr size_t LINE_MAX_LEN = 64;
char lineBuf[LINE_MAX_LEN] = {};
size_t lineLen = 0;

void printHelp() {
  Serial.println("[sim] commands:");
  Serial.println("  sim motion <room 1..3> <0|1>");
  Serial.println("  sim light <room 1..3> <lux>");
  Serial.println("  sim button <room 0..3> <id>");
  Serial.println("  sim override clear");
}

void injectSensor(EventType type, uint8_t room, int16_t value) {
  BusMessage msg{};
  msg.kind = BusKind::SENSOR_EVENT;
  msg.event = Event{type, room, value, millis()};
  msg.createdMs = millis();
  bus::publish(msg);
}

void handleLine(const char* line) {
  unsigned room = 0;
  int value = 0;

  if (strcmp(line, "sim help") == 0 || strcmp(line, "help") == 0) {
    printHelp();
  } else if (strcmp(line, "sim override clear") == 0) {
    overrides::clearAll();
    Serial.println("[sim] all manual overrides cleared");
  } else if (sscanf(line, "sim motion %u %d", &room, &value) == 2) {
    if (room < 1 || room > ROOM_COUNT || (value != 0 && value != 1)) {
      Serial.println("[sim] usage: sim motion <1..3> <0|1>");
      return;
    }
    Serial.print("[sim] MOTION room ");
    Serial.print(room);
    Serial.print(" = ");
    Serial.println(value);
    injectSensor(MOTION, static_cast<uint8_t>(room), static_cast<int16_t>(value));
  } else if (sscanf(line, "sim light %u %d", &room, &value) == 2) {
    if (room < 1 || room > ROOM_COUNT || value < 0 || value > 32767) {
      Serial.println("[sim] usage: sim light <1..3> <0..32767>");
      return;
    }
    Serial.print("[sim] LIGHT_LEVEL room ");
    Serial.print(room);
    Serial.print(" = ");
    Serial.print(value);
    Serial.println(" lux");
    injectSensor(LIGHT_LEVEL, static_cast<uint8_t>(room), static_cast<int16_t>(value));
  } else if (sscanf(line, "sim button %u %d", &room, &value) == 2) {
    if (room > ROOM_COUNT || value < 1 || value > BUTTON_COUNT) {
      Serial.println("[sim] usage: sim button <0..3> <1..4>");
      return;
    }
    Serial.print("[sim] BUTTON room ");
    Serial.print(room);
    Serial.print(" id ");
    Serial.println(value);
    injectSensor(BUTTON, static_cast<uint8_t>(room), static_cast<int16_t>(value));
  } else if (strncmp(line, "sim", 3) == 0) {
    printHelp();
  }
}

}  // namespace

namespace serialsim {

void loop() {
  while (Serial.available() > 0) {
    int c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      lineBuf[lineLen] = '\0';
      if (lineLen > 0) handleLine(lineBuf);
      lineLen = 0;
      continue;
    }
    if (lineLen + 1 < sizeof lineBuf) {
      lineBuf[lineLen++] = static_cast<char>(c);
    }
  }
}

}  // namespace serialsim
