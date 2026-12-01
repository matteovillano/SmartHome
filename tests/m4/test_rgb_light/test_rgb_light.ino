// RGB LED driver test (M4). Cycles RGB light 1 through primary/mixed colors
// every 700 ms without delay(). Keep firmware/m7_brain or tests/m7/test_rpc_link
// on the M7 so RPC boots the M4 and forwards these logs to Serial.
#include <SmartHomeM4.h>

constexpr uint32_t STEP_MS = 700;

struct Step {
  int32_t rgb;
  const char* label;
};

constexpr Step SEQUENCE[] = {
    {rgbPack(255, 0, 0), "RED"},
    {rgbPack(0, 255, 0), "GREEN"},
    {rgbPack(0, 0, 255), "BLUE"},
    {rgbPack(255, 180, 0), "AMBER"},
    {rgbPack(0, 255, 255), "CYAN"},
    {rgbPack(255, 0, 255), "MAGENTA"},
    {rgbPack(255, 255, 255), "WHITE"},
    {rgbPack(0, 0, 0), "OFF"},
};
constexpr uint8_t SEQUENCE_LEN = sizeof(SEQUENCE) / sizeof(SEQUENCE[0]);

uint32_t lastStepMs = 0;
uint8_t stepIndex = 0;

void setup() {
  rgblights::begin();
  m7link::begin();
  m7link::log("[m4 test] rgb_light started");
}

void loop() {
  uint32_t now = millis();
  if (now - lastStepMs < STEP_MS) return;
  lastStepMs = now;

  const Step& current = SEQUENCE[stepIndex];
  bool ok = rgblights::apply(Command{RGB_SET, 1, current.rgb});

  char line[64];
  snprintf(line, sizeof line, "[m4 test] rgb 1 -> #%06lx (%s) %s",
           static_cast<unsigned long>(current.rgb), current.label, ok ? "ok" : "REJECTED");
  m7link::log(line);

  stepIndex = (stepIndex + 1) % SEQUENCE_LEN;
}
