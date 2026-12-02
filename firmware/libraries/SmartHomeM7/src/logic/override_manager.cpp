#include "override_manager.h"

#include <Arduino.h>

namespace {

constexpr uint8_t MAX_SLOTS = 24;

struct OverrideSlot {
  bool active;
  CommandType type;
  uint8_t device;
  uint32_t expiresAtMs;
};

OverrideSlot slots[MAX_SLOTS] = {};

bool isExpired(const OverrideSlot& slot, uint32_t now) {
  return static_cast<int32_t>(slot.expiresAtMs - now) <= 0;
}

OverrideSlot* findSlot(CommandType type, uint8_t device) {
  for (uint8_t i = 0; i < MAX_SLOTS; ++i) {
    if (slots[i].active && slots[i].type == type && slots[i].device == device) return &slots[i];
  }
  return nullptr;
}

}  // namespace

namespace overrides {

void recordManual(CommandType type, uint8_t device, uint32_t durationMs) {
  if (durationMs == 0) {
    clear(type, device);
    return;
  }
  uint32_t now = millis();
  OverrideSlot* slot = findSlot(type, device);
  if (slot == nullptr) {
    // Reuse an inactive or already-expired slot.
    for (uint8_t i = 0; i < MAX_SLOTS; ++i) {
      if (!slots[i].active || isExpired(slots[i], now)) {
        slot = &slots[i];
        break;
      }
    }
  }
  if (slot == nullptr) return;
  slot->active = true;
  slot->type = type;
  slot->device = device;
  slot->expiresAtMs = now + durationMs;
}

bool isBlocked(CommandType type, uint8_t device) {
  OverrideSlot* slot = findSlot(type, device);
  if (slot == nullptr) return false;
  if (isExpired(*slot, millis())) {
    slot->active = false;
    return false;
  }
  return true;
}

uint32_t remainingMs(CommandType type, uint8_t device) {
  OverrideSlot* slot = findSlot(type, device);
  if (slot == nullptr) return 0;
  int32_t rem = static_cast<int32_t>(slot->expiresAtMs - millis());
  if (rem <= 0) {
    slot->active = false;
    return 0;
  }
  return static_cast<uint32_t>(rem);
}

void clear(CommandType type, uint8_t device) {
  OverrideSlot* slot = findSlot(type, device);
  if (slot != nullptr) slot->active = false;
}

void clearAll() {
  for (uint8_t i = 0; i < MAX_SLOTS; ++i) slots[i].active = false;
}

}  // namespace overrides
