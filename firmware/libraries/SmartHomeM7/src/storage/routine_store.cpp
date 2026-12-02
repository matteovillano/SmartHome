#include "routine_store.h"

#include <Arduino.h>
#include <BlockDevice.h>
#include <SlicingBlockDevice.h>
#include <TDBStore.h>
#include <config.h>
#include <string.h>

namespace {

constexpr const char* KEY_ROUTINES = "routines";
constexpr size_t STORE_MAX_LEN =
    ROUTINES_JSON_MAX_LEN > RULES_JSON_MAX_LEN ? ROUTINES_JSON_MAX_LEN : RULES_JSON_MAX_LEN;

mbed::SlicingBlockDevice* slice = nullptr;
mbed::TDBStore* store = nullptr;
bool ready = false;

}  // namespace

namespace routinestore {

bool begin() {
  if (ready) return true;

  mbed::BlockDevice* root = mbed::BlockDevice::get_default_instance();
  if (root == nullptr) {
    Serial.println("[store] no QSPI block device");
    return false;
  }

  static mbed::SlicingBlockDevice qspiSlice(root, QSPI_STORE_OFFSET, QSPI_STORE_OFFSET + QSPI_STORE_SIZE);
  static mbed::TDBStore tdb(&qspiSlice);
  slice = &qspiSlice;
  store = &tdb;

  int err = store->init();
  if (err != MBED_SUCCESS) {
    // First-time use on virgin flash in our dedicated 64 KB slice: format only this slice.
    Serial.print("[store] TDBStore init failed (");
    Serial.print(err);
    Serial.println("), formatting dedicated 64 KB slice...");
    if (slice->init() == MBED_SUCCESS) {
      slice->erase(0, slice->size());
    }
    err = store->init();
    if (err != MBED_SUCCESS) {
      Serial.print("[store] TDBStore unavailable, error ");
      Serial.println(err);
      return false;
    }
  }

  ready = true;
  Serial.println("[store] QSPI store ready");
  return true;
}

bool loadKey(const char* key, char* out, size_t outLen) {
  if (!ready || key == nullptr || out == nullptr || outLen < 2) return false;
  size_t actual = 0;
  int err = store->get(key, out, outLen - 1, &actual);
  if (err != MBED_SUCCESS || actual == 0) return false;
  out[actual] = '\0';
  return true;
}

bool saveKey(const char* key, const char* json, size_t len) {
  if (!ready || key == nullptr || json == nullptr || len == 0 || len >= STORE_MAX_LEN) return false;

  // Avoid wearing QSPI flash when MQTT replays the same retained payload after reconnect.
  static char existing[STORE_MAX_LEN];
  size_t existingLen = 0;
  if (store->get(key, existing, sizeof existing - 1, &existingLen) == MBED_SUCCESS &&
      existingLen == len && memcmp(existing, json, len) == 0) {
    return true;
  }

  int err = store->set(key, json, len, 0);
  if (err != MBED_SUCCESS) {
    Serial.print("[store] save failed for ");
    Serial.print(key);
    Serial.print(", error ");
    Serial.println(err);
    return false;
  }
  return true;
}

bool load(char* out, size_t outLen) { return loadKey(KEY_ROUTINES, out, outLen); }

bool save(const char* json, size_t len) { return saveKey(KEY_ROUTINES, json, len); }

}  // namespace routinestore
