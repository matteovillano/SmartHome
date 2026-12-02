// Analog ambient light sensor test (M4, DFRobot Gravity v2.1 DFR0026 on A0).
// Prints raw 10-bit ADC value and mapped lux every 500 ms over RPC -> M7 Serial.
// Keep firmware/m7_brain or tests/m7/test_rpc_link on the M7.
#include <SmartHomeM4.h>

constexpr uint32_t PRINT_MS = 500;
uint32_t lastPrintMs = 0;

void setup() {
  lightsensor::begin();
  m7link::begin();
  m7link::log("[m4 test] light_sensor started on A0");
}

void loop() {
  uint32_t now = millis();
  if (now - lastPrintMs < PRINT_MS) return;
  lastPrintMs = now;

  int raw = analogRead(LIGHT_SENSOR_PINS[0]);
  int16_t lux = lightsensor::readLux(0);
  char line[64];
  snprintf(line, sizeof line, "[m4 test] room %u light raw=%d lux=%d", LIGHT_SENSOR_ROOMS[0], raw, lux);
  m7link::log(line);
}
