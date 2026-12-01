#include "rtc_sd2405.h"

#include <Arduino.h>
#include <Wire.h>
#include <config.h>

namespace {

constexpr uint8_t REG_TIME_START = 0x00;
constexpr uint8_t REG_CTR1 = 0x0F;
constexpr uint8_t REG_CTR2 = 0x10;
constexpr uint8_t CTR2_WRTC1 = 0x80;
constexpr uint8_t CTR1_WRTC23 = 0x84;  // WRTC3 (bit 7) | WRTC2 (bit 2)
constexpr uint8_t HOUR_24H_BIT = 0x80;

bool present = false;
bool hasLastReported = false;
uint8_t lastWeekday = 0;
int16_t lastMinuteOfDay = -1;
uint32_t lastPollMs = 0;

uint8_t bcdToDec(uint8_t bcd) { return static_cast<uint8_t>((bcd >> 4) * 10 + (bcd & 0x0F)); }

uint8_t decToBcd(uint8_t dec) { return static_cast<uint8_t>(((dec / 10) << 4) | (dec % 10)); }

bool writeReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(RTC_I2C_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool isValidDateTime(const DateTime& dt) {
  return dt.year >= 2000 && dt.year <= 2099 && dt.month >= 1 && dt.month <= 12 && dt.day >= 1 &&
         dt.day <= 31 && dt.weekday <= 6 && dt.hour <= 23 && dt.minute <= 59 && dt.second <= 59;
}

}  // namespace

namespace rtcsd2405 {

bool begin() {
  Wire.begin();
  DateTime dt{};
  present = read(dt);
  hasLastReported = false;
  lastPollMs = 0;
  return present;
}

bool isPresent() { return present; }

bool read(DateTime& out) {
  Wire.beginTransmission(RTC_I2C_ADDR);
  Wire.write(REG_TIME_START);
  if (Wire.endTransmission() != 0) {
    present = false;
    return false;
  }

  constexpr uint8_t LEN = 7;
  if (Wire.requestFrom(RTC_I2C_ADDR, LEN) != LEN) {
    present = false;
    return false;
  }

  uint8_t raw[LEN];
  for (uint8_t i = 0; i < LEN; ++i) raw[i] = static_cast<uint8_t>(Wire.read());

  DateTime dt{};
  dt.second = bcdToDec(raw[0] & 0x7F);
  dt.minute = bcdToDec(raw[1] & 0x7F);
  if ((raw[2] & HOUR_24H_BIT) != 0) {
    dt.hour = bcdToDec(raw[2] & 0x3F);
  } else {
    // Fallback if a factory-fresh chip is still in 12-hour mode.
    bool pm = (raw[2] & 0x20) != 0;
    uint8_t h = bcdToDec(raw[2] & 0x1F);
    if (h == 12) h = 0;
    dt.hour = static_cast<uint8_t>(pm ? h + 12 : h);
  }
  dt.weekday = raw[3] & 0x07;
  dt.day = bcdToDec(raw[4] & 0x3F);
  dt.month = bcdToDec(raw[5] & 0x1F);
  dt.year = static_cast<uint16_t>(2000 + bcdToDec(raw[6]));

  if (!isValidDateTime(dt)) {
    present = false;
    return false;
  }

  present = true;
  out = dt;
  return true;
}

bool write(const DateTime& dt) {
  if (!isValidDateTime(dt)) return false;

  // SD2405AL requires unlocking CTR2 (WRTC1) before CTR1 (WRTC2 + WRTC3).
  if (!writeReg(REG_CTR2, CTR2_WRTC1)) {
    present = false;
    return false;
  }
  if (!writeReg(REG_CTR1, CTR1_WRTC23)) {
    present = false;
    return false;
  }

  Wire.beginTransmission(RTC_I2C_ADDR);
  Wire.write(REG_TIME_START);
  Wire.write(decToBcd(dt.second));
  Wire.write(decToBcd(dt.minute));
  Wire.write(static_cast<uint8_t>(decToBcd(dt.hour) | HOUR_24H_BIT));
  Wire.write(dt.weekday & 0x07);
  Wire.write(decToBcd(dt.day));
  Wire.write(decToBcd(dt.month));
  Wire.write(decToBcd(static_cast<uint8_t>(dt.year - 2000)));
  bool ok = (Wire.endTransmission() == 0);

  // Always re-lock write protection (CTR1 first, then CTR2).
  writeReg(REG_CTR1, 0x00);
  writeReg(REG_CTR2, 0x00);

  present = ok;
  if (ok) {
    hasLastReported = false;  // trigger an immediate TIME_TICK on the next poll
    lastPollMs = 0;
  }
  return ok;
}

bool pollMinuteChange(DateTime& out) {
  uint32_t now = millis();
  uint32_t period = present ? RTC_POLL_PERIOD_MS : RTC_RETRY_PERIOD_MS;
  if (lastPollMs != 0 && now - lastPollMs < period) return false;
  lastPollMs = now;

  DateTime dt{};
  if (!read(dt)) return false;

  int16_t minuteOfDay = dt.minuteOfDay();
  if (hasLastReported && dt.weekday == lastWeekday && minuteOfDay == lastMinuteOfDay) {
    return false;
  }

  hasLastReported = true;
  lastWeekday = dt.weekday;
  lastMinuteOfDay = minuteOfDay;
  out = dt;
  return true;
}

}  // namespace rtcsd2405
