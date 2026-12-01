#pragma once

#include <messages.h>
#include <stdint.h>

// SD2405AL I2C Real-Time Clock driver (M4). Runs on Wire (D11=SDA, D12=SCL, 3.3 V)
// because the M4 owns the single exposed I2C bus on the Portenta H7 without a breakout.
// Reports TIME_TICK events only when the minute changes (NFR5).
namespace rtcsd2405 {

// Initializes Wire and probes the SD2405 at RTC_I2C_ADDR (0x32).
// Returns false if the module is not connected (the M4 keeps running normally).
bool begin();

// True if the last I2C transaction with the SD2405 succeeded.
bool isPresent();

// Reads the current date and time from registers 0x00..0x06.
bool read(DateTime& out);

// Writes `dt` to the SD2405 in 24-hour BCD mode using the WRTC unlock/lock sequence.
bool write(const DateTime& dt);

// Non-blocking millis()-throttled poll. Returns true once on the first valid read
// and thereafter only when (weekday, hour, minute) changes.
bool pollMinuteChange(DateTime& out);

}  // namespace rtcsd2405
