#pragma once

#include <stddef.h>

// Persistent storage for routines JSON on the Portenta H7 external QSPI flash
// (dedicated 64 KB slice via Mbed TDBStore, atomic/CRC-protected across power cuts: FR10, T4).
namespace routinestore {

// Initializes the QSPI slice and TDBStore. Returns false on flash failure (caller falls back to RAM).
bool begin();

// Loads the saved routines JSON string into `out` (null-terminated).
// Returns false if no routines are stored yet or on error.
bool load(char* out, size_t outLen);

// Saves `json` (null-terminated, length `len`) to QSPI flash. Skips writing if unchanged.
bool save(const char* json, size_t len);

}  // namespace routinestore
