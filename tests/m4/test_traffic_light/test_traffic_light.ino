// Traffic-light driver test (M4). Cycles through single colors and combinations
// every 800 ms on traffic light 1, exercising the bitmask API without delay().
// Keep firmware/m7_brain or tests/m7/test_rpc_link on the M7 so RPC boots the M4
// and forwards these logs to Serial.
#include <SmartHomeM4.h>

constexpr uint32_t STEP_MS = 800;

struct Step {
  uint8_t mask;
  const char* label;
};

constexpr Step SEQUENCE[] = {
    {TRAFFIC_RED, "RED"},
    {TRAFFIC_RED | TRAFFIC_YELLOW, "RED+YELLOW"},
    {TRAFFIC_GREEN, "GREEN"},
    {TRAFFIC_YELLOW, "YELLOW"},
    {TRAFFIC_ALL, "ALL"},
    {TRAFFIC_OFF, "OFF"},
};
constexpr uint8_t SEQUENCE_LEN = sizeof(SEQUENCE) / sizeof(SEQUENCE[0]);

uint32_t lastStepMs = 0;
uint8_t stepIndex = 0;

void setup() {
  trafficlight::begin();
  m7link::begin();
  m7link::log("[m4 test] traffic_light started");
}

void loop() {
  uint32_t now = millis();
  if (now - lastStepMs < STEP_MS) return;
  lastStepMs = now;

  const Step& current = SEQUENCE[stepIndex];
  bool ok = trafficlight::apply(Command{TRAFFIC_SET, 1, current.mask});

  char line[64];
  snprintf(line, sizeof line, "[m4 test] traffic 1 -> %u (%s) %s", current.mask, current.label,
           ok ? "ok" : "REJECTED");
  m7link::log(line);

  stepIndex = (stepIndex + 1) % SEQUENCE_LEN;
}
