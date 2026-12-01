// Laser water chiller controller for the Seeed XIAO ESP32-C3.
//
// Two tasks:
//   controlTask - reads the sensor and switches the outputs. Watchdog-protected,
//                 higher priority, and never waits on WiFi, flash or the web page.
//   loop()      - WiFi, web page, history and firmware updates.
#include <Arduino.h>
#include <DallasTemperature.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <OneWire.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <time.h>

#include "config.h"
#include "control.h"
#include "improv.h"

extern const char INDEX_HTML[] asm("_binary_web_index_html_start");

// Every build contains this text. Uploads without it are rejected, so a
// bootloader.bin or another project's firmware can't be installed by mistake.
static const char FW_MARK[] = "LASER-CHILLER-FW";

// Don't accept new firmware automatically at boot: loop() does it once it's proven OK.
extern "C" bool verifyRollbackLater() { return true; }

// ---- Shared between the two tasks -------------------------------------------
struct Shared {
  // set by loop()
  Settings settings;
  bool updating = false;
  bool testRequested = false;
  // set by controlTask
  float temp = NAN;
  float rawTemp = NAN;
  bool sensorOk = false;
  bool cooler = false;
  bool fan = false;
  State state = State::Idle;
  uint32_t waitS = 0;
  uint64_t coolMs = 0;
  uint32_t ticks = 0;
};
static Shared shared;
static SemaphoreHandle_t sharedMutex;
static volatile uint32_t loopBeat = 0;

struct Lock {
  Lock() { xSemaphoreTake(sharedMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(sharedMutex); }
};
static Shared snapshot() {
  Lock l;
  return shared;
}

// ---- Temperature control ----------------------------------------------------
static void controlTask(void*) {
  static const uint32_t FAULT_AFTER_MS = 10000;   // ride through a few bad readings
  static const uint32_t LOOP_STUCK_MS = 120000;

  esp_task_wdt_init(20, true);
  esp_task_wdt_add(nullptr);

  OneWire wire(PIN_SENSOR);
  DallasTemperature sensors(&wire);
  DeviceAddress addr;
  bool found = false, haveGood = false;
  float raw = NAN;
  uint32_t lastGood = 0, lastTick = millis();
  Controller ctl;
  ctl.begin(lastTick);

  for (;;) {
    esp_task_wdt_reset();
    bool ok = false;
    if (found) {
      sensors.requestTemperatures();
      vTaskDelay(pdMS_TO_TICKS(800));  // 12-bit conversion takes up to 750 ms
      float c = sensors.getTempC(addr);
      if (plausibleReading(c)) {
        ok = haveGood = true;
        raw = c;
        lastGood = millis();
      }
    }
    if (!ok) {  // missing or bad: look for a sensor again
      sensors.begin();
      sensors.setWaitForConversion(false);
      found = sensors.getAddress(addr, 0) && sensors.validFamily(addr);
      if (found) sensors.setResolution(addr, 12);
    }

    const uint32_t now = millis();
    if (haveGood && now - lastGood > FAULT_AFTER_MS) haveGood = false;
    {
      Lock l;
      if (shared.cooler) shared.coolMs += now - lastTick;
      const float temp = raw + shared.settings.offset;
      if (shared.testRequested) {
        ctl.startTest(now);
        shared.testRequested = false;
      }
      ctl.update(now, haveGood, temp, shared.settings, shared.updating);
      shared.temp = haveGood ? temp : NAN;
      shared.rawTemp = haveGood ? raw : NAN;
      shared.sensorOk = haveGood;
      shared.cooler = ctl.cooler();
      shared.fan = ctl.fan();
      shared.state = ctl.state();
      shared.waitS = ctl.waitSeconds();
      shared.ticks++;
    }
    lastTick = now;
    digitalWrite(PIN_COOLER, ctl.cooler());
    digitalWrite(PIN_FAN, ctl.fan());

    // If the web/WiFi side has frozen, restart. New firmware that hasn't been
    // accepted yet is rolled back by that restart.
    const uint32_t beat = loopBeat;
    if ((int32_t)(millis() - beat) > (int32_t)LOOP_STUCK_MS) {
      digitalWrite(PIN_COOLER, LOW);
      ESP.restart();
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---- Saved settings ---------------------------------------------------------
static Preferences prefs;
static String wifiSsid, wifiPass, pin;
static const uint32_t SETTINGS_VERSION = 1;  // raise this if struct Settings changes

static void loadSettings() {
  prefs.begin("chiller", false);
  wifiSsid = prefs.getString("ssid", "");
  wifiPass = prefs.getString("pass", "");
  pin = prefs.getString("pin", "");
  Settings s;
  if (prefs.getUInt("ver", 0) == SETTINGS_VERSION && prefs.getBytesLength("cfg") == sizeof(s)) {
    prefs.getBytes("cfg", &s, sizeof(s));
    if (validateSettings(s)) s = Settings();
  }
  shared.settings = s;
}

static bool saveSettings(const Settings& s) {
  return prefs.putBytes("cfg", &s, sizeof(s)) == sizeof(s) &&
         prefs.putUInt("ver", SETTINGS_VERSION) > 0;
}

// ---- History ----------------------------------------------------------------
// Kept in RAM and copied to flash every 30 minutes. LittleFS spreads the writes
// over the whole partition, so wear isn't a concern at this rate.
struct __attribute__((packed)) Record {
  uint32_t t;       // unix time, or seconds since boot until the clock is set
  int16_t c100;     // temperature x100, or NO_READING
  uint8_t coolPct;  // how much of this interval the cooler was on
  uint8_t flags;    // 1 = first point after a restart (break in the graph line)
};
static_assert(sizeof(Record) == 8, "the web page expects 8-byte records");
static const int16_t NO_READING = INT16_MIN;
static const uint32_t HISTORY_MAX = 5000;  // 40 KB; about 3.5 days at one per minute
static const uint32_t CLOCK_VALID = 1700000000;
static const uint32_t SAVE_EVERY_S = 1800;
static const uint32_t HISTORY_MAGIC = 0x3148434C;  // "LCH1"

static Record history[HISTORY_MAX];
static uint32_t histHead = 0, histCount = 0;
static bool fsOk = false, clockSet = false;
static uint32_t lastLogAt = 0, lastSaveAt = 0;
static uint64_t lastCoolMs = 0;

static uint32_t uptime() { return esp_timer_get_time() / 1000000; }
static Record& histAt(uint32_t i) {
  return history[(histHead + HISTORY_MAX - histCount + i) % HISTORY_MAX];
}
static void histPush(const Record& r) {
  history[histHead] = r;
  histHead = (histHead + 1) % HISTORY_MAX;
  if (histCount < HISTORY_MAX) histCount++;
}

static void loadHistory() {
  fsOk = LittleFS.begin(true);
  if (!fsOk || !LittleFS.exists("/history.bin")) return;
  File f = LittleFS.open("/history.bin", "r");
  uint32_t magic = 0;
  if (!f || f.read((uint8_t*)&magic, 4) != 4 || magic != HISTORY_MAGIC) return;
  Record r;
  while (f.read((uint8_t*)&r, sizeof(r)) == sizeof(r)) histPush(r);
}

static void saveHistory() {
  lastSaveAt = uptime();
  if (!fsOk) return;
  // Write a new file, then swap it in, so losing power mid-save can't ruin the old one.
  File f = LittleFS.open("/history.tmp", "w");
  if (!f) return;
  bool ok = f.write((const uint8_t*)&HISTORY_MAGIC, 4) == 4;
  for (uint32_t i = 0; ok && i < histCount; i++) {
    const Record& r = histAt(i);
    if (r.t >= CLOCK_VALID) ok = f.write((const uint8_t*)&r, sizeof(r)) == sizeof(r);
  }
  f.close();
  if (ok) LittleFS.rename("/history.tmp", "/history.bin");
}

static void historyLoop() {
  const uint32_t up = uptime();
  const uint32_t now = time(nullptr);
  if (!clockSet && now >= CLOCK_VALID) {
    clockSet = true;
    const uint32_t bootTime = now - up;
    for (uint32_t i = 0; i < histCount; i++) {
      Record& r = histAt(i);
      if (r.t < CLOCK_VALID) r.t += bootTime;
    }
  }

  const Shared s = snapshot();
  static bool first = true;
  // The first point waits a few seconds so the sensor has been read.
  if (first ? up >= 5 : up - lastLogAt >= s.settings.logEvery) {
    const uint32_t span = first ? up : up - lastLogAt;
    uint32_t pct = span ? (uint32_t)((s.coolMs - lastCoolMs) / 10 / span) : 0;
    Record r;
    r.t = clockSet ? now : up;
    r.c100 = s.sensorOk ? (int16_t)lroundf(s.temp * 100) : NO_READING;
    r.coolPct = min<uint32_t>(pct, 100);
    r.flags = first ? 1 : 0;
    histPush(r);
    lastCoolMs = s.coolMs;
    lastLogAt = up;
    first = false;
  }
  if (up - lastSaveAt >= SAVE_EVERY_S && !s.updating) saveHistory();
}

// ---- WiFi -------------------------------------------------------------------
static bool apOn = false, wasUp = false;
static uint32_t lastTry = 0, downSince = 0;

static void wifiConnect() {
  lastTry = millis();
  if (!wifiSsid.isEmpty()) WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
}

static void setWifi(const String& ssid, const String& pass) {
  wifiSsid = ssid;
  wifiPass = pass;
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  WiFi.disconnect();
  wasUp = false;
  downSince = millis();
  wifiConnect();
}

static void wifiLoop() {
  const uint32_t now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    if (!wasUp) {
      wasUp = true;
      MDNS.end();
      if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      Serial.printf("WiFi connected: http://%s/\n", WiFi.localIP().toString().c_str());
    }
    if (apOn) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      apOn = false;
    }
    downSince = now;
    return;
  }
  wasUp = false;

  if (!apOn && (wifiSsid.isEmpty() || now - downSince > 60000)) {
    WiFi.mode(WIFI_AP_STA);
    apOn = WiFi.softAP(SETUP_AP_SSID, SETUP_AP_PASS);
  }
  // Retrying makes the setup network drop out, so hold off while someone's using it.
  const bool apBusy = apOn && WiFi.softAPgetStationNum() > 0;
  if (!apBusy && now - lastTry > (apOn ? 60000 : 20000)) wifiConnect();
}

// ---- Web server -------------------------------------------------------------
static WebServer server(80);
static uint32_t restartAt = 0;
static bool fwConfirmed = true;

static void sendText(int code, const char* msg) { server.send(code, "text/plain", msg); }

// Browsers won't let other websites add custom headers, so requiring X-Chiller
// stops a random web page from changing settings behind someone's back.
static const char* checkAccess(bool needPin) {
  if (!server.hasHeader("X-Chiller")) return "Request blocked.";
  if (needPin && pin.isEmpty()) return "Set a PIN first.";
  if (!pin.isEmpty() && server.header("X-Pin") != pin) return "Wrong PIN.";
  return nullptr;
}
static bool allowed(bool needPin = false) {
  const char* err = checkAccess(needPin);
  if (!err) return true;
  delay(1000);  // slows down PIN guessing
  sendText(403, err);
  return false;
}

static String jsonEscape(const String& in) {
  String out;
  for (size_t i = 0; i < in.length(); i++) {
    const char c = in[i];
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((uint8_t)c < 0x20) {
      out += ' ';
    } else {
      out += c;
    }
  }
  return out;
}
static String jsonNum(float v) { return isfinite(v) ? String(v, 2) : String("null"); }

static void handleStatus() {
  const Shared s = snapshot();
  const bool up = WiFi.status() == WL_CONNECTED;
  String j;
  j.reserve(800);
  j += "{\"temp\":" + jsonNum(s.temp) + ",\"raw\":" + jsonNum(s.rawTemp);
  j += ",\"state\":\"" + String(stateName(s.state)) + "\"";
  j += ",\"cooler\":" + String(s.cooler ? "true" : "false");
  j += ",\"fan\":" + String(s.fan ? "true" : "false");
  j += ",\"wait\":" + String(s.waitS);
  j += ",\"uptime\":" + String(uptime());
  j += ",\"clock\":" + String(clockSet ? "true" : "false");
  j += ",\"ssid\":\"" + jsonEscape(up ? WiFi.SSID() : String()) + "\"";
  j += ",\"ip\":\"" + (up ? WiFi.localIP() : WiFi.softAPIP()).toString() + "\"";
  j += ",\"rssi\":" + String(up ? WiFi.RSSI() : 0);
  j += ",\"pinSet\":" + String(pin.isEmpty() ? "false" : "true");
  j += ",\"fw\":\"" FW_VERSION "\",\"updateUrl\":\"" UPDATE_URL "\"";
  j += ",\"confirmed\":" + String(fwConfirmed ? "true" : "false");
  j += ",\"settings\":{\"enabled\":" + String(s.settings.enabled ? "true" : "false");
  j += ",\"setpoint\":" + jsonNum(s.settings.setpoint) + ",\"band\":" + jsonNum(s.settings.band);
  j += ",\"offset\":" + jsonNum(s.settings.offset);
  j += ",\"lowCutoff\":" + jsonNum(s.settings.lowCutoff);
  j += ",\"alarmHigh\":" + jsonNum(s.settings.alarmHigh);
  j += ",\"minOn\":" + String(s.settings.minOn) + ",\"minOff\":" + String(s.settings.minOff);
  j += ",\"fanOverrun\":" + String(s.settings.fanOverrun);
  j += ",\"logEvery\":" + String(s.settings.logEvery) + "}}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static bool argFloat(const char* name, float& out) {
  if (!server.hasArg(name)) return true;  // not sent = leave as it is
  const String v = server.arg(name);
  char* end = nullptr;
  const float f = strtof(v.c_str(), &end);
  if (v.isEmpty() || *end || !isfinite(f)) return false;
  out = f;
  return true;
}
static bool argSeconds(const char* name, uint32_t& out) {
  float f = out;
  if (!argFloat(name, f) || f < 0 || f > 100000) return false;
  out = lroundf(f);
  return true;
}

static void handleSettings() {
  if (!allowed()) return;
  Settings s = snapshot().settings;
  if (!(argFloat("setpoint", s.setpoint) && argFloat("band", s.band) &&
        argFloat("offset", s.offset) && argFloat("lowCutoff", s.lowCutoff) &&
        argFloat("alarmHigh", s.alarmHigh) && argSeconds("minOn", s.minOn) &&
        argSeconds("minOff", s.minOff) && argSeconds("fanOverrun", s.fanOverrun) &&
        argSeconds("logEvery", s.logEvery))) {
    return sendText(400, "One of the values isn't a valid number.");
  }
  if (server.hasArg("enabled")) s.enabled = server.arg("enabled") == "1";
  if (const char* err = validateSettings(s)) return sendText(400, err);
  {
    Lock l;
    shared.settings = s;
  }
  if (!saveSettings(s)) return sendText(500, "Applied, but it couldn't be saved. It'll be lost on restart.");
  sendText(200, "Saved.");
}

static void handleTest() {
  if (!allowed()) return;
  const Shared s = snapshot();
  if (!s.settings.enabled) return sendText(409, "Turn cooling on first.");
  if (!s.sensorOk) return sendText(409, "The test needs a working temperature sensor.");
  if (s.temp <= s.settings.lowCutoff) return sendText(409, "The water is below the low cutoff.");
  {
    Lock l;
    shared.testRequested = true;
  }
  sendText(200, "Cooler on for 30 seconds.");
}

static void handlePin() {
  if (!allowed()) return;
  const String p = server.arg("pin");
  if (p.length() < 4 || p.length() > 16) return sendText(400, "Use 4 to 16 letters or numbers.");
  for (size_t i = 0; i < p.length(); i++) {
    if (!isalnum((unsigned char)p[i])) return sendText(400, "Use 4 to 16 letters or numbers.");
  }
  if (prefs.putString("pin", p) != p.length()) return sendText(500, "Couldn't save the PIN.");
  pin = p;
  sendText(200, "PIN saved.");
}

static void handleWifi() {
  if (!allowed()) return;
  const String ssid = server.arg("ssid"), pass = server.arg("pass");
  if (ssid.isEmpty() || ssid.length() > 32 || pass.length() > 64 ||
      (!pass.isEmpty() && pass.length() < 8)) {
    return sendText(400, "Check the network name and password (8 or more characters, or blank if open).");
  }
  sendText(200, "Saved. Connecting now; if it fails, the setup network comes back in about a minute.");
  delay(500);  // let the reply go out before WiFi drops
  setWifi(ssid, pass);
}

static void handleHistory() {
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(histCount * sizeof(Record));
  server.send(200, "application/octet-stream", "");
  const uint32_t start = (histHead + HISTORY_MAX - histCount) % HISTORY_MAX;
  const uint32_t n1 = min(histCount, HISTORY_MAX - start);
  if (n1) server.sendContent((const char*)&history[start], n1 * sizeof(Record));
  if (histCount > n1) server.sendContent((const char*)history, (histCount - n1) * sizeof(Record));
}

// ---- Firmware update --------------------------------------------------------
static String otaError;
static bool otaDone = false;
static size_t markPos = 0;

static void setUpdating(bool on) {
  Lock l;
  shared.updating = on;
}

static void findMark(const uint8_t* p, size_t n) {
  static const size_t LEN = sizeof(FW_MARK) - 1;
  for (size_t i = 0; i < n && markPos < LEN; i++) {
    if (p[i] == (uint8_t)FW_MARK[markPos]) markPos++;
    else markPos = p[i] == (uint8_t)FW_MARK[0] ? 1 : 0;
  }
}

static void handleUpload() {
  HTTPUpload& up = server.upload();
  loopBeat = millis();  // a slow upload isn't a frozen loop
  switch (up.status) {
    case UPLOAD_FILE_START: {
      otaError = "";
      otaDone = false;
      markPos = 0;
      if (const char* err = checkAccess(true)) {
        otaError = err;
      } else if (!fwConfirmed) {
        otaError = "The last update is still being checked. Try again in a minute.";
      } else {
        setUpdating(true);  // turns the cooler off until this finishes or fails
        saveHistory();
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) otaError = Update.errorString();
      }
      break;
    }
    case UPLOAD_FILE_WRITE:
      if (otaError.isEmpty()) {
        findMark(up.buf, up.currentSize);
        if (Update.write(up.buf, up.currentSize) != up.currentSize) otaError = Update.errorString();
      }
      break;
    case UPLOAD_FILE_END:
      if (otaError.isEmpty()) {
        if (markPos != sizeof(FW_MARK) - 1) otaError = "That file isn't Laser Chiller firmware.";
        else if (Update.end(true)) {
          otaDone = true;
          // Queue this here, not in handleUpdateDone(): if the browser disconnects
          // now, the library skips that handler.
          restartAt = millis() + 1500;
        }
        else otaError = Update.errorString();
      }
      break;
    case UPLOAD_FILE_ABORTED:
      if (!otaDone) otaError = "The upload was interrupted.";
      break;
  }
}

static void handleUpdateDone() {
  if (otaDone) {
    sendText(200, "Installed. Restarting.");
    return;
  }
  if (otaError.isEmpty()) otaError = "No file was received.";
  const bool denied = checkAccess(true) != nullptr;
  if (denied) delay(1000);
  sendText(denied ? 403 : 400, otaError.c_str());
}

static void updateLoop() {
  // Uploads run inside handleClient(). If we're back here without a restart
  // queued, the upload failed, so clean up and let cooling start again.
  if (!restartAt && snapshot().updating) {
    if (Update.isRunning()) Update.abort();
    setUpdating(false);
  }
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();

  // Accept new firmware only after control, WiFi and the web loop all work.
  if (!fwConfirmed && uptime() > 45 && snapshot().ticks > 20 &&
      (WiFi.status() == WL_CONNECTED || apOn)) {
    fwConfirmed = esp_ota_mark_app_valid_cancel_rollback() == ESP_OK;
  }
}

// ---- Startup ----------------------------------------------------------------
void setup() {
  // Outputs off before anything else.
  digitalWrite(PIN_COOLER, LOW);
  digitalWrite(PIN_FAN, LOW);
  pinMode(PIN_COOLER, OUTPUT);
  pinMode(PIN_FAN, OUTPUT);

  Serial.setTxBufferSize(1024);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(10);  // don't stall when no computer is plugged in

  esp_ota_img_states_t st;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK) {
    fwConfirmed = st != ESP_OTA_IMG_PENDING_VERIFY;
  }

  sharedMutex = xSemaphoreCreateMutex();
  loadSettings();
  // First boot formats the history area, which takes a while. Start control
  // afterwards so that can't look like a frozen loop.
  loadHistory();
  loopBeat = millis();
  if (xTaskCreate(controlTask, "control", 6144, nullptr, 5, nullptr) != pdPASS) ESP.restart();

  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);  // wifiLoop() handles reconnecting
  downSince = millis();
  wifiConnect();
  improv::begin(setWifi);

  static const char* headers[] = {"X-Chiller", "X-Pin"};
  server.collectHeaders(headers, 2);
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "no-cache");
    server.send_P(200, "text/html", INDEX_HTML);
  });
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/settings", HTTP_POST, handleSettings);
  server.on("/api/test", HTTP_POST, handleTest);
  server.on("/api/pin", HTTP_POST, handlePin);
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpload);
  server.onNotFound([] { sendText(404, "Not found"); });
  server.begin();
}

void loop() {
  loopBeat = millis();
  improv::loop();
  wifiLoop();
  server.handleClient();
  updateLoop();
  historyLoop();
  delay(2);
}
