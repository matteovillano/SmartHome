// M4 core: peripherals only. Reads sensors, reports changes to the M7 and
// executes the commands it receives. No decisions are taken here.
#include <SmartHomeM4.h>

void setup() {
  lights::begin();
  trafficlight::begin();
  rgblights::begin();
  lightsensor::begin();
  bool rtcOk = rtcsd2405::begin();
  // TODO (phase 1): begin() of the other sensor and actuator drivers.
  m7link::begin();
  m7link::log(rtcOk ? "[m4] started (SD2405 RTC detected)" : "[m4] started (SD2405 RTC not detected)");
}

void loop() {
  DateTime clockUpdate{};
  while (m7link::pollSetTime(clockUpdate)) {
    bool ok = rtcsd2405::write(clockUpdate);
    m7link::log(ok ? "[m4] RTC updated" : "[m4] RTC update failed");
  }

  DateTime now{};
  if (rtcsd2405::pollMinuteChange(now)) {
    m7link::sendEvent(Event{TIME_TICK, now.weekday, now.minuteOfDay(), millis()});
  }

  for (uint8_t i = 0; i < LIGHT_SENSOR_COUNT; ++i) {
    Event lightEvent{};
    if (lightsensor::pollChange(i, lightEvent)) {
      m7link::sendEvent(lightEvent);
    }
  }

  // TODO (phase 1): poll other sensor drivers and m7link::sendEvent() on change.

  Command command;
  while (m7link::pollCommand(command)) {
    bool handled = false;
    switch (command.type) {
      case LIGHT_SET:
        handled = lights::apply(command);
        break;
      case TRAFFIC_SET:
        handled = trafficlight::apply(command);
        break;
      case RGB_SET:
        handled = rgblights::apply(command);
        break;
      case SHUTTER_SET:  // TODO (phase 1): servo driver
      case RELAY_SET:    // TODO (phase 1): relay driver
        break;
    }
    if (!handled) {
      char line[64];
      snprintf(line, sizeof line, "[m4] ignored command type=%d device=%d", command.type, command.device);
      m7link::log(line);
    }
  }
}
