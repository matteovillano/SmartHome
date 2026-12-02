#include "light_sensor.h"

#include <Arduino.h>
#include <config.h>

namespace {

constexpr uint8_t AVG_SAMPLES = 4;

bool hasReported[LIGHT_SENSOR_COUNT] = {};
int16_t lastReportedLux[LIGHT_SENSOR_COUNT] = {};
uint32_t lastSampleMs[LIGHT_SENSOR_COUNT] = {};

int16_t absDiff(int16_t a, int16_t b) { return a >= b ? (a - b) : (b - a); }

}  // namespace

namespace lightsensor {

void begin() {
  for (uint8_t i = 0; i < LIGHT_SENSOR_COUNT; ++i) {
    hasReported[i] = false;
    lastReportedLux[i] = 0;
    lastSampleMs[i] = 0;
  }
}

int16_t readLux(uint8_t index) {
  if (index >= LIGHT_SENSOR_COUNT) return 0;
  int32_t sum = 0;
  for (uint8_t s = 0; s < AVG_SAMPLES; ++s) {
    sum += analogRead(LIGHT_SENSOR_PINS[index]);
  }
  int32_t avg = sum / AVG_SAMPLES;
  if (avg < 0) avg = 0;
  if (avg > 1023) avg = 1023;
  return static_cast<int16_t>((avg * LIGHT_SENSOR_MAX_LUX) / 1023);
}

bool pollChange(uint8_t index, Event& out) {
  if (index >= LIGHT_SENSOR_COUNT) return false;
  uint32_t now = millis();
  if (lastSampleMs[index] != 0 && now - lastSampleMs[index] < LIGHT_SAMPLE_PERIOD_MS) return false;
  lastSampleMs[index] = now;

  int16_t lux = readLux(index);
  if (hasReported[index] && absDiff(lux, lastReportedLux[index]) < LIGHT_CHANGE_THRESHOLD_LUX) {
    return false;
  }

  hasReported[index] = true;
  lastReportedLux[index] = lux;
  out = Event{LIGHT_LEVEL, LIGHT_SENSOR_ROOMS[index], lux, now};
  return true;
}

}  // namespace lightsensor
