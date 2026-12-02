#pragma once

#include <stddef.h>

// Persistent JSON storage on the Portenta H7 external QSPI flash
// (dedicated 64 KB slice via Mbed TDBStore, atomic/CRC-protected across power cuts: FR10, T4).
// Used for both routines ("routines") and rules ("rules").
namespace routinestore {

// Initializes the QSPI slice and TDBStore (idempotent). Returns false on flash failure.
bool begin();

// Generic key-based load/save (null-terminated strings up to ROUTINES_JSON_MAX_LEN / RULES_JSON_MAX_LEN).
bool loadKey(const char* key, char* out, size_t outLen);
bool saveKey(const char* key, const char* json, size_t len);

// Convenience wrappers for the "routines" key.
bool load(char* out, size_t outLen);
bool save(const char* json, size_t len);

}  // namespace routinestore
