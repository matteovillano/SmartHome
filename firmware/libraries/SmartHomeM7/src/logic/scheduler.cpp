#include "scheduler.h"

#include <Arduino.h>
#include <stdio.h>

#include "../comms/m4_link.h"
#include "../comms/net_link.h"
#include "../core/event_bus.h"

namespace {

constexpr const char* DAY_NAMES[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

bool timeKnown = false;
uint8_t currentWeekday = 0;
int16_t currentMinuteOfDay = -1;

bool isValidDateTime(const DateTime& dt) {
  return dt.year >= 2000 && dt.year <= 2099 && dt.month >= 1 && dt.month <= 12 && dt.day >= 1 &&
         dt.day <= 31 && dt.weekday <= 6 && dt.hour <= 23 && dt.minute <= 59 && dt.second <= 59;
}

void onBusMessage(const BusMessage& message) {
  if (message.kind != BusKind::SENSOR_EVENT || message.event.type != TIME_TICK) return;
  if (message.event.room > 6 || message.event.value < 0 || message.event.value >= 1440) return;

  timeKnown = true;
  currentWeekday = message.event.room;
  currentMinuteOfDay = message.event.value;

  char hhmm[8];
  scheduler::formatTime(hhmm, sizeof hhmm);
  char clockLabel[20];
  snprintf(clockLabel, sizeof clockLabel, "%s (%s)", hhmm, scheduler::weekdayName(currentWeekday));
  netlink::setClockText(clockLabel);
  Serial.print("[sched] time ");
  Serial.println(clockLabel);
}

}  // namespace

namespace scheduler {

void begin() { bus::subscribe(onBusMessage); }

bool hasTime() { return timeKnown; }

uint8_t weekday() { return timeKnown ? currentWeekday : 0; }

int16_t minuteOfDay() { return timeKnown ? currentMinuteOfDay : -1; }

uint8_t hour() { return timeKnown ? static_cast<uint8_t>(currentMinuteOfDay / 60) : 0; }

uint8_t minute() { return timeKnown ? static_cast<uint8_t>(currentMinuteOfDay % 60) : 0; }

const char* weekdayName(uint8_t day) { return day < 7 ? DAY_NAMES[day] : "?"; }

bool formatTime(char* out, size_t outLen) {
  int n = timeKnown ? snprintf(out, outLen, "%02u:%02u", hour(), minute()) : snprintf(out, outLen, "--:--");
  return n > 0 && static_cast<size_t>(n) < outLen;
}

bool setTime(const DateTime& dt) {
  if (!isValidDateTime(dt)) return false;
  m4link::sendSetTime(dt);
  return true;
}

}  // namespace scheduler
