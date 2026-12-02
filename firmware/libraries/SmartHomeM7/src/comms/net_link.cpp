#include "net_link.h"

#include <Arduino.h>
#include <ArduinoMqttClient.h>
#include <WiFi.h>
#include <config.h>
#include <mbed.h>
#include <stdio.h>
#include <string.h>

#include "mqtt_topics.h"
#include "platform/CircularBuffer.h"

namespace {

struct OutMessage {
  char topic[TOPIC_MAX_LEN];
  char payload[PAYLOAD_MAX_LEN];
  bool retain;
};

constexpr size_t LAST_ERROR_LEN = 48;
constexpr size_t CLOCK_TEXT_LEN = 20;
constexpr size_t STATUS_JSON_LEN = 224;
constexpr const char* OFFLINE_PAYLOAD = "{\"online\":false}";

netlink::NetConfig cfg;
rtos::Thread netThread(osPriorityNormal, NET_THREAD_STACK_BYTES, nullptr, "net");

// Only the network thread touches these two.
WiFiClient wifiClient;
MqttClient mqtt(wifiClient);

// Shared with other threads through reportError()/setClockText()/isOnline().
rtos::Mutex statusMutex;
uint32_t errorCount = 0;
char lastError[LAST_ERROR_LEN] = "";
char clockText[CLOCK_TEXT_LEN] = "";
volatile bool statusDirty = false;
volatile bool online = false;
volatile bool resyncRequested = false;

// Shared buffers for the larger home/system/{routines,rules} JSON payloads.
rtos::Mutex jsonMutex;
char pendingInRoutines[ROUTINES_JSON_MAX_LEN] = "";
bool hasPendingInRoutines = false;
char pendingOutRoutines[ROUTINES_JSON_MAX_LEN] = "";
bool hasPendingOutRoutines = false;

char pendingInRules[RULES_JSON_MAX_LEN] = "";
bool hasPendingInRules = false;
char pendingOutRules[RULES_JSON_MAX_LEN] = "";
bool hasPendingOutRules = false;

// Producers: any thread. Consumer: the network thread.
mbed::CircularBuffer<OutMessage, MQTT_OUT_QUEUE_SIZE> outQueue;
volatile uint32_t droppedOut = 0;
netlink::SetHandler setHandler = nullptr;

void log(const char* message) {
  Serial.print("[net] ");
  Serial.println(message);
}

// Copies `in` into a JSON string body, escaping the characters JSON forbids.
void jsonEscape(const char* in, char* out, size_t outLen) {
  size_t o = 0;
  for (; *in && o + 2 < outLen; ++in) {
    char c = *in;
    if (c == '"' || c == '\\') {
      out[o++] = '\\';
      out[o++] = c;
    } else if (static_cast<unsigned char>(c) >= 0x20) {
      out[o++] = c;
    }
  }
  out[o] = '\0';
}

bool publishStatus() {
  char escapedError[LAST_ERROR_LEN * 2];
  char escapedClock[CLOCK_TEXT_LEN * 2];
  uint32_t errors;
  {
    rtos::ScopedMutexLock lock(statusMutex);
    errors = errorCount;
    jsonEscape(lastError, escapedError, sizeof escapedError);
    jsonEscape(clockText, escapedClock, sizeof escapedClock);
  }
  char payload[STATUS_JSON_LEN];
  snprintf(payload, sizeof payload,
           "{\"online\":true,\"uptime_s\":%lu,\"errors\":%lu,\"last_error\":\"%s\",\"fw\":\"%s\",\"rtc\":\"%s\"}",
           static_cast<unsigned long>(millis() / 1000), static_cast<unsigned long>(errors),
           escapedError, FW_VERSION, escapedClock);

  if (!mqtt.beginMessage(TOPIC_STATUS, /*retain=*/true, /*qos=*/1)) return false;
  mqtt.print(payload);
  if (!mqtt.endMessage()) return false;
  statusDirty = false;
  return true;
}

void onLargeJsonMessage(int size, char* dest, size_t destLen, bool& pendingFlag, const char* tooLongMsg) {
  static char buf[ROUTINES_JSON_MAX_LEN > RULES_JSON_MAX_LEN ? ROUTINES_JSON_MAX_LEN : RULES_JSON_MAX_LEN];
  size_t limit = destLen < sizeof buf ? destLen : sizeof buf;
  size_t n = 0;
  while (mqtt.available()) {
    int c = mqtt.read();
    if (c < 0) break;
    if (n < limit - 1) buf[n++] = static_cast<char>(c);
  }
  buf[n] = '\0';

  if (size >= static_cast<int>(limit)) {
    netlink::reportError(tooLongMsg);
    return;
  }

  rtos::ScopedMutexLock lock(jsonMutex);
  memcpy(dest, buf, n + 1);
  pendingFlag = true;
}

// Called by mqtt.poll() (network thread) for every incoming message.
void onMqttMessage(int size) {
  char topic[TOPIC_MAX_LEN];
  String t = mqtt.messageTopic();
  strncpy(topic, t.c_str(), sizeof topic - 1);
  topic[sizeof topic - 1] = '\0';

  if (t.length() >= sizeof topic) {
    while (mqtt.available()) mqtt.read();
    netlink::reportError("MQTT topic too long");
    return;
  }

  if (strcmp(topic, TOPIC_ROUTINES) == 0) {
    onLargeJsonMessage(size, pendingInRoutines, sizeof pendingInRoutines, hasPendingInRoutines,
                       "routines JSON too long");
    return;
  }
  if (strcmp(topic, TOPIC_RULES) == 0) {
    onLargeJsonMessage(size, pendingInRules, sizeof pendingInRules, hasPendingInRules,
                       "rules JSON too long");
    return;
  }

  char payload[PAYLOAD_MAX_LEN];
  size_t n = 0;
  while (mqtt.available()) {
    int c = mqtt.read();
    if (c < 0) break;
    if (n < sizeof payload - 1) payload[n++] = static_cast<char>(c);
  }
  payload[n] = '\0';

  if (size >= static_cast<int>(sizeof payload)) {
    netlink::reportError("MQTT message too long");
    return;
  }
  if (setHandler) setHandler(topic, payload);
}

void flushLargeOut(const char* topic, char* src, bool& flag) {
  static char out[ROUTINES_JSON_MAX_LEN > RULES_JSON_MAX_LEN ? ROUTINES_JSON_MAX_LEN : RULES_JSON_MAX_LEN];
  bool shouldSend = false;
  {
    rtos::ScopedMutexLock lock(jsonMutex);
    if (flag) {
      strncpy(out, src, sizeof out - 1);
      out[sizeof out - 1] = '\0';
      flag = false;
      shouldSend = true;
    }
  }
  if (shouldSend) {
    unsigned long len = static_cast<unsigned long>(strlen(out));
    // Pass explicit length so ArduinoMqttClient streams payloads larger than 256 bytes.
    if (mqtt.beginMessage(topic, len, /*retain=*/true, /*qos=*/1)) {
      mqtt.print(out);
      mqtt.endMessage();
    }
  }
}

void drainOutQueue() {
  OutMessage message;
  while (outQueue.pop(message)) {
    if (!mqtt.beginMessage(message.topic, message.retain, /*qos=*/1)) return;
    mqtt.print(message.payload);
    if (!mqtt.endMessage()) return;
  }
  flushLargeOut(TOPIC_ROUTINES, pendingOutRoutines, hasPendingOutRoutines);
  flushLargeOut(TOPIC_RULES, pendingOutRules, hasPendingOutRules);
}

bool ensureWifi() {
  static bool wasConnected = false;
  if (WiFi.status() == WL_CONNECTED) return true;

  if (wasConnected) {
    wasConnected = false;
    netlink::reportError("WiFi lost");
  }
  log("connecting to WiFi...");
  // Blocks for a few seconds: acceptable only because this is the network thread.
  if (WiFi.begin(cfg.wifiSsid, cfg.wifiPass) != WL_CONNECTED) {
    log("WiFi connection failed");
    return false;
  }
  wasConnected = true;
  Serial.print("[net] WiFi connected, IP ");
  Serial.println(WiFi.localIP());
  return true;
}

bool ensureMqtt() {
  static bool wasConnected = false;
  if (mqtt.connected()) return true;

  online = false;
  if (wasConnected) {
    wasConnected = false;
    mqtt.stop();
    netlink::reportError("MQTT connection lost");
  }

  mqtt.setId(MQTT_CLIENT_ID);
  mqtt.setUsernamePassword(cfg.mqttUser, cfg.mqttPass);
  mqtt.setKeepAliveInterval(MQTT_KEEPALIVE_MS);
  // The Last Will must be set before every connect.
  mqtt.beginWill(TOPIC_STATUS, /*retain=*/true, /*qos=*/1);
  mqtt.print(OFFLINE_PAYLOAD);
  mqtt.endWill();

  log("connecting to MQTT broker...");
  if (!mqtt.connect(cfg.mqttHost, cfg.mqttPort)) {
    // 5 = not authorized (wrong user/password or ACL), -2 = broker unreachable.
    Serial.print("[net] MQTT connection failed, error ");
    Serial.println(mqtt.connectError());
    return false;
  }
  mqtt.onMessage(onMqttMessage);
  if (!mqtt.subscribe(TOPIC_SET_FILTER, /*qos=*/1)) {
    netlink::reportError("MQTT subscribe set failed");
  }
  if (!mqtt.subscribe(TOPIC_ROUTINES, /*qos=*/1)) {
    netlink::reportError("MQTT subscribe routines failed");
  }
  if (!mqtt.subscribe(TOPIC_RULES, /*qos=*/1)) {
    netlink::reportError("MQTT subscribe rules failed");
  }
  wasConnected = true;
  online = true;
  statusDirty = true;      // replace the retained "offline" Last Will right away
  resyncRequested = true;  // the main loop republishes every device state
  log("MQTT connected");
  return true;
}

void run() {
  uint32_t lastStatusMs = 0;
  for (;;) {
    if (!ensureWifi() || !ensureMqtt()) {
      rtos::ThisThread::sleep_for(std::chrono::milliseconds(NET_RETRY_MS));
      continue;
    }
    mqtt.poll();
    drainOutQueue();

    uint32_t now = millis();
    if (statusDirty || now - lastStatusMs >= STATUS_HEARTBEAT_MS) {
      if (publishStatus()) lastStatusMs = now;
    }

    rtos::ThisThread::sleep_for(std::chrono::milliseconds(NET_POLL_MS));
  }
}

}  // namespace

namespace netlink {

void begin(const NetConfig& config) {
  cfg = config;
  netThread.start(mbed::callback(run));
}

void reportError(const char* message) {
  {
    rtos::ScopedMutexLock lock(statusMutex);
    errorCount++;
    strncpy(lastError, message, LAST_ERROR_LEN - 1);
    lastError[LAST_ERROR_LEN - 1] = '\0';
  }
  statusDirty = true;
  log(message);
}

void setClockText(const char* text) {
  if (text == nullptr) return;
  {
    rtos::ScopedMutexLock lock(statusMutex);
    strncpy(clockText, text, CLOCK_TEXT_LEN - 1);
    clockText[CLOCK_TEXT_LEN - 1] = '\0';
  }
  statusDirty = true;
}

bool isOnline() { return online; }

bool publish(const char* topic, const char* payload, bool retain) {
  if (!online || outQueue.full()) {
    droppedOut = droppedOut + 1;
    return false;
  }
  OutMessage message{};
  strncpy(message.topic, topic, sizeof message.topic - 1);
  strncpy(message.payload, payload, sizeof message.payload - 1);
  message.retain = retain;
  outQueue.push(message);
  return true;
}

bool publishRoutines(const char* json) {
  if (!online || json == nullptr) return false;
  size_t len = strlen(json);
  if (len == 0 || len >= ROUTINES_JSON_MAX_LEN) return false;
  rtos::ScopedMutexLock lock(jsonMutex);
  memcpy(pendingOutRoutines, json, len + 1);
  hasPendingOutRoutines = true;
  return true;
}

bool publishRules(const char* json) {
  if (!online || json == nullptr) return false;
  size_t len = strlen(json);
  if (len == 0 || len >= RULES_JSON_MAX_LEN) return false;
  rtos::ScopedMutexLock lock(jsonMutex);
  memcpy(pendingOutRules, json, len + 1);
  hasPendingOutRules = true;
  return true;
}

void setSetHandler(SetHandler handler) { setHandler = handler; }

bool takePendingRoutines(char* out, size_t outLen) {
  if (out == nullptr || outLen < 2) return false;
  rtos::ScopedMutexLock lock(jsonMutex);
  if (!hasPendingInRoutines) return false;
  strncpy(out, pendingInRoutines, outLen - 1);
  out[outLen - 1] = '\0';
  hasPendingInRoutines = false;
  return true;
}

bool takePendingRules(char* out, size_t outLen) {
  if (out == nullptr || outLen < 2) return false;
  rtos::ScopedMutexLock lock(jsonMutex);
  if (!hasPendingInRules) return false;
  strncpy(out, pendingInRules, outLen - 1);
  out[outLen - 1] = '\0';
  hasPendingInRules = false;
  return true;
}

bool takeResyncRequest() {
  if (!resyncRequested) return false;
  resyncRequested = false;
  return true;
}

}  // namespace netlink
