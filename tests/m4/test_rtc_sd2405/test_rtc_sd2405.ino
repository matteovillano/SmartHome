// SD2405AL I2C RTC test (M4). Wiring on Portenta H7 (no breakout):
//   VCC -> 3V3, GND -> GND, SDA -> D11, SCL -> D12.
// Keep firmware/m7_brain or tests/m7/test_rpc_link on the M7 so RPC boots the M4
// and forwards these logs to Serial.
//
// First-time clock setup: set SET_RTC_FROM_BUILD_TIME to 1, flash once, then set it
// back to 0 (or re-flash firmware/m4_realtime) so future reboots keep the live time.
#define SET_RTC_FROM_BUILD_TIME 0

#include <SmartHomeM4.h>
#include <Wire.h>
#include <string.h>

constexpr uint32_t PRINT_PERIOD_MS = 1000;
constexpr const char* DAY_NAMES[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

uint32_t lastPrintMs = 0;
int bootSda = -1;
int bootScl = -1;

void logRawProbe() {
  Wire.beginTransmission(RTC_I2C_ADDR);
  Wire.write(0x00);
  uint8_t txErr = Wire.endTransmission();
  uint8_t got = Wire.requestFrom(RTC_I2C_ADDR, static_cast<uint8_t>(7));
  uint8_t raw[7] = {};
  for (uint8_t i = 0; i < got && i < 7; ++i) raw[i] = static_cast<uint8_t>(Wire.read());
  char line[112];
  snprintf(line, sizeof line,
           "[m4 test] probe 0x%02X txErr=%u got=%u boot(SDA=%d,SCL=%d) raw=%02X %02X %02X %02X %02X %02X %02X",
           RTC_I2C_ADDR, txErr, got, bootSda, bootScl, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5], raw[6]);
  m7link::log(line);
}

void scanI2cSafe() {
  char line[96];
  int pos = snprintf(line, sizeof line, "[m4 test] I2C read-scan:");
  int found = 0;
  for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
    if (Wire.requestFrom(addr, static_cast<uint8_t>(1)) == 1) {
      Wire.read();
      pos += snprintf(line + pos, sizeof line - pos, " 0x%02X", addr);
      ++found;
    }
  }
  if (found == 0) snprintf(line + pos, sizeof line - pos, " (none)");
  m7link::log(line);
}

uint8_t parseMonth(const char* mmm) {
  static constexpr const char* MONTHS[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  for (uint8_t i = 0; i < 12; ++i) {
    if (strncmp(mmm, MONTHS[i], 3) == 0) return static_cast<uint8_t>(i + 1);
  }
  return 1;
}

DateTime buildDateTime() {
  // __DATE__ = "Mmm dd yyyy", __TIME__ = "hh:mm:ss"
  char mmm[4] = {};
  unsigned day = 1, year = 2026, hour = 0, minute = 0, second = 0;
  sscanf(__DATE__, "%3s %u %u", mmm, &day, &year);
  sscanf(__TIME__, "%u:%u:%u", &hour, &minute, &second);
  uint8_t month = parseMonth(mmm);
  uint8_t weekday = computeWeekday(static_cast<uint16_t>(year), month, static_cast<uint8_t>(day));
  return DateTime{static_cast<uint16_t>(year), month, static_cast<uint8_t>(day), weekday,
                  static_cast<uint8_t>(hour),  static_cast<uint8_t>(minute),
                  static_cast<uint8_t>(second)};
}

void setup() {
  pinMode(D11, INPUT);
  pinMode(D12, INPUT);
  bootSda = digitalRead(D11);
  bootScl = digitalRead(D12);
  bool ok = rtcsd2405::begin();
  m7link::begin();
  m7link::log(ok ? "[m4 test] SD2405 detected at 0x32" : "[m4 test] SD2405 NOT detected at 0x32");
  if (!ok) scanI2cSafe();

#if SET_RTC_FROM_BUILD_TIME
  DateTime dt = buildDateTime();
  bool wrote = rtcsd2405::write(dt);
  m7link::log(wrote ? "[m4 test] SD2405 time set from build timestamp"
                    : "[m4 test] SD2405 write FAILED");
#endif
}

void loop() {
  uint32_t now = millis();
  if (now - lastPrintMs < PRINT_PERIOD_MS) return;
  lastPrintMs = now;

  DateTime dt{};
  if (!rtcsd2405::read(dt)) {
    logRawProbe();
    scanI2cSafe();
    return;
  }

  char line[64];
  const char* day = dt.weekday < 7 ? DAY_NAMES[dt.weekday] : "?";
  snprintf(line, sizeof line, "[m4 test] rtc %04u-%02u-%02u %02u:%02u:%02u (%s)", dt.year, dt.month,
           dt.day, dt.hour, dt.minute, dt.second, day);
  m7link::log(line);
}
