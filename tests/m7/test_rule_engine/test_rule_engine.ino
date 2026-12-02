// Rule engine & manual override test (M7, FR4 + FR7 + T2).
// Runs automated assertions using simulated sensor events on the real M7 event bus
// and prints PASS/FAIL on Serial (115200 baud). Re-flash firmware/m7_brain afterwards.
#include <SmartHomeM7.h>

namespace {

int passed = 0;
int failed = 0;

void check(const char* name, bool ok) {
  Serial.print(ok ? "[PASS] " : "[FAIL] ");
  Serial.println(name);
  if (ok) ++passed;
  else ++failed;
}

void emitSensor(EventType type, uint8_t room, int16_t value) {
  BusMessage msg{};
  msg.kind = BusKind::SENSOR_EVENT;
  msg.event = Event{type, room, value, millis()};
  msg.createdMs = millis();
  bus::publish(msg);
  bus::dispatch(BUS_QUEUE_SIZE);
}

void emitCommand(CommandSource source, Command cmd) {
  BusMessage msg{};
  msg.kind = BusKind::COMMAND_REQUEST;
  msg.source = source;
  msg.command = cmd;
  msg.createdMs = millis();
  bus::publish(msg);
  bus::dispatch(BUS_QUEUE_SIZE);
}

}  // namespace

void setup() {
  Serial.begin(SERIAL_BAUD);
  uint32_t start = millis();
  while (!Serial && millis() - start < 4000) {}

  state::begin();
  ruleengine::begin();

  Serial.println("[m7 test] test_rule_engine starting");

  const char* json =
      "[{\"id\":1,\"name\":\"Dark motion\",\"trigger\":{\"event\":\"MOTION\",\"room\":1,\"value\":1},"
      "\"conditions\":[{\"sensor\":\"light\",\"room\":1,\"op\":\"<\",\"value\":50}],"
      "\"actions\":[{\"type\":\"LIGHT_SET\",\"device\":1,\"value\":100}],\"enabled\":true}]";
  check("parse valid rule JSON", ruleengine::applyJson(json, /*persist=*/false));

  // 1. Bright room (80 lux): motion must NOT turn on Light 1.
  emitSensor(LIGHT_LEVEL, 1, 80);
  emitSensor(MOTION, 1, 1);
  check("condition light<50 blocks when 80 lux", state::light(1) == 0);

  // 2. Dark room (20 lux): motion MUST turn on Light 1.
  emitSensor(LIGHT_LEVEL, 1, 20);
  emitSensor(MOTION, 1, 1);
  check("rule fires when 20 lux + motion", state::light(1) == 100);

  // 3. Manual override (FR7): remote OFF blocks subsequent rule firing.
  emitCommand(CommandSource::REMOTE, Command{LIGHT_SET, 1, 0});
  check("manual remote turns light off", state::light(1) == 0);
  emitSensor(MOTION, 1, 1);
  check("manual override blocks rule", state::light(1) == 0);

  // 4. Clearing override lets the rule fire again.
  overrides::clearAll();
  emitSensor(MOTION, 1, 1);
  check("rule fires again after override cleared", state::light(1) == 100);

  // 5. Duplicate device action in one rule is rejected.
  const char* dupJson =
      "[{\"id\":2,\"name\":\"Dup\",\"trigger\":{\"event\":\"MOTION\",\"room\":1},"
      "\"conditions\":[],\"actions\":[{\"type\":\"LIGHT_SET\",\"device\":1,\"value\":100},"
      "{\"type\":\"LIGHT_SET\",\"device\":1,\"value\":0}],\"enabled\":true}]";
  check("duplicate device action rejected", !ruleengine::applyJson(dupJson, /*persist=*/false));

  Serial.print("[m7 test] done: ");
  Serial.print(passed);
  Serial.print(" passed, ");
  Serial.print(failed);
  Serial.println(" failed");
}

void loop() {}
