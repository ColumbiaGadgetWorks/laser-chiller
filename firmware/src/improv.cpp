#include "improv.h"

#include <WiFi.h>

#include "config.h"

namespace improv {
namespace {
enum : uint8_t { T_STATE = 1, T_ERROR = 2, T_RPC = 3, T_RESULT = 4 };
enum : uint8_t { S_READY = 2, S_PROVISIONING = 3, S_PROVISIONED = 4 };
enum : uint8_t { E_INVALID = 1, E_UNKNOWN_RPC = 2, E_CONNECT = 3 };
enum : uint8_t { C_WIFI = 1, C_STATE = 2, C_INFO = 3, C_SCAN = 4 };

const char HEADER[] = "IMPROV";
uint8_t buf[300];
size_t pos = 0;
bool provisioning = false;
uint32_t startedAt = 0;
void (*saveWifi)(const String&, const String&) = nullptr;

void sendPacket(uint8_t type, const uint8_t* data, uint8_t len) {
  uint8_t p[300];
  memcpy(p, HEADER, 6);
  size_t n = 6;
  p[n++] = 1;  // protocol version
  p[n++] = type;
  p[n++] = len;
  memcpy(p + n, data, len);
  n += len;
  uint8_t sum = 0;
  for (size_t i = 0; i < n; i++) sum += p[i];
  p[n++] = sum;
  p[n++] = '\n';
  Serial.write(p, n);
}

void sendState(uint8_t s) { sendPacket(T_STATE, &s, 1); }
void sendError(uint8_t e) { sendPacket(T_ERROR, &e, 1); }

void sendResult(uint8_t cmd, const String* items, size_t count) {
  uint8_t d[255];
  size_t n = 2;
  for (size_t i = 0; i < count; i++) {
    size_t len = items[i].length();
    if (n + 1 + len > sizeof(d)) break;
    d[n++] = len;
    memcpy(d + n, items[i].c_str(), len);
    n += len;
  }
  d[0] = cmd;
  d[1] = n - 2;
  sendPacket(T_RESULT, d, n);
}

uint8_t currentState() {
  if (provisioning) return S_PROVISIONING;
  return WiFi.status() == WL_CONNECTED ? S_PROVISIONED : S_READY;
}

void sendUrl(uint8_t cmd) {
  String url = "http://" + WiFi.localIP().toString() + "/";
  sendResult(cmd, &url, 1);
}

// Copies raw bytes into a String without needing them to end in a zero.
String bytesToString(const uint8_t* p, size_t n) {
  String s;
  s.reserve(n);
  for (size_t i = 0; i < n; i++) s += (char)p[i];
  return s;
}

void handleRpc(const uint8_t* d, size_t len) {
  if (len < 2 || (size_t)d[1] + 2 != len) return sendError(E_INVALID);
  switch (d[0]) {
    case C_WIFI: {
      if (len < 4) return sendError(E_INVALID);
      size_t sl = d[2];
      if (3 + sl + 1 > len) return sendError(E_INVALID);
      size_t pl = d[3 + sl];
      if (4 + sl + pl > len || sl == 0 || sl > 32 || pl > 64) return sendError(E_INVALID);
      provisioning = true;
      startedAt = millis();
      sendState(S_PROVISIONING);
      saveWifi(bytesToString(d + 3, sl), bytesToString(d + 4 + sl, pl));
      break;
    }
    case C_STATE:
      sendState(currentState());
      if (currentState() == S_PROVISIONED) sendUrl(C_STATE);
      break;
    case C_INFO: {
      const String info[] = {DEVICE_NAME, FW_VERSION, "ESP32-C3", HOSTNAME};
      sendResult(C_INFO, info, 4);
      break;
    }
    case C_SCAN: {
      int n = WiFi.scanNetworks();
      for (int i = 0; i < n; i++) {
        if (WiFi.SSID(i).isEmpty()) continue;
        const String net[] = {WiFi.SSID(i), String(WiFi.RSSI(i)),
                              WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "NO" : "YES"};
        sendResult(C_SCAN, net, 3);
      }
      sendResult(C_SCAN, nullptr, 0);
      WiFi.scanDelete();
      break;
    }
    default:
      sendError(E_UNKNOWN_RPC);
  }
}

void feed(uint8_t b) {
  if (pos < 6) {
    if (b != (uint8_t)HEADER[pos]) pos = 0;
    if (b == (uint8_t)HEADER[pos]) buf[pos++] = b;
    return;
  }
  buf[pos++] = b;
  if (pos == 7 && b != 1) {
    pos = 0;
    return;
  }
  if (pos < 9) return;
  const size_t body = 9 + buf[8];
  if (pos < body + 1) return;
  uint8_t sum = 0;
  for (size_t i = 0; i < body; i++) sum += buf[i];
  pos = 0;
  if (sum != buf[body]) return sendError(E_INVALID);
  if (buf[7] == T_RPC) handleRpc(buf + 9, buf[8]);
}
}  // namespace

void begin(void (*save)(const String&, const String&)) { saveWifi = save; }

void loop() {
  while (Serial.available()) feed(Serial.read());
  if (!provisioning) return;
  // Wait a moment so an old connection that's still closing isn't mistaken for success.
  if (millis() - startedAt > 1500 && WiFi.status() == WL_CONNECTED) {
    provisioning = false;
    sendState(S_PROVISIONED);
    sendUrl(C_WIFI);
  } else if (millis() - startedAt > 30000) {
    provisioning = false;
    sendError(E_CONNECT);
    sendState(S_READY);
  }
}
}  // namespace improv
