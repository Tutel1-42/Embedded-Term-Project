// esp32_bridge.ino — P2: ESP32-S3 WiFi bridge between the STM32 and Firebase
// Smart Plant Care & 7-Day Climate Analyzer (2110366 Embedded System Lab)
//
// What this board does, every loop():
//   1. UART  : read "T31H65S48L0E\n" from the STM32 (or typed in the Serial Monitor)
//   2. Decide: run the 7-day analysis (C++ port of plantAnalyzer.ts, decision D1)
//   3. LED   : send "C<n>\n" back to the STM32 when the status changes (+ every 5 min)
//   4. Cloud : PATCH /current_status every 10 s, PUT one /history_logs entry per hour,
//              PATCH /weekly_summary, and clean up logs older than 7 days
//
// Board: "ESP32S3 Dev Module" (Arduino core for ESP32 v3.x). Library: ArduinoJson v7.
// See esp32/README.md for setup and the Serial Monitor commands.

#include <ArduinoJson.h>
#include <WiFi.h>
#include <time.h>

#include <vector>

#include "config.h"
#include "firebase_rest.h"
#include "packet_parser.h"
#include "plant_analyzer.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing secrets.h: copy secrets.example.h to secrets.h and fill in your WiFi + Firebase values."
#endif

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
FirebaseRest fb;
LineAssembler uartLine;     // bytes from the STM32
LineAssembler consoleLine;  // bytes from the USB Serial Monitor

SensorPacket latest;        // newest valid packet
bool haveReading = false;
const char* latestSource = "";

std::vector<plant::HistoryLog> history;  // last 7 days, downloaded from Firebase
bool historyLoaded = false;
bool historyNeedsFetch = true;           // download again at the next chance
uint32_t lastHistoryFetchMs = 0;

plant::Result result;                    // newest analysis
int currentLed = plant::NO_PREV_LED;     // last status sent to the STM32
uint32_t lastCommandMs = 0;

bool currentDirty = false;               // /current_status needs an upload
uint32_t lastCurrentUploadMs = 0;
bool summaryDirty = false;               // /weekly_summary needs an upload

// Hourly average: every packet is added; one /history_logs entry per hour.
double sumTemp = 0, sumHum = 0, sumSoil = 0;
int sampleCount = 0;
int64_t currentSlot = -1;                // which LOG_INTERVAL_SEC slot we are in
bool forceLogNow = false;

bool simAuto = false;                    // "sim on" -> generate fake packets
uint32_t lastSimMs = 0;
uint32_t lastWifiTryMs = 0;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
int64_t nowSec() { return (int64_t)time(nullptr); }
bool timeValid() { return nowSec() > 1700000000; }  // NTP has answered (after Nov 2023)
bool online() { return WiFi.status() == WL_CONNECTED; }
String fbPath(const char* p) { return String(FB_ROOT) + p; }

// Firebase key for a history log, in Bangkok time: "YYYY-MM-DD_HH-MM" (D4)
String logKey(int64_t ts) {
  time_t t = (time_t)ts;
  struct tm tmv;
  localtime_r(&t, &tmv);
  char buf[20];
  strftime(buf, sizeof(buf), "%Y-%m-%d_%H-%M", &tmv);
  return String(buf);
}

void sendCommand(int status) {
  char cmd[8];
  size_t n = buildCommand(status, cmd, sizeof(cmd));
  if (n == 0) return;
  Serial1.write((const uint8_t*)cmd, n);
  lastCommandMs = millis();
  Serial.printf("[uart] -> STM32: C%d\n", status);
}

// ---------------------------------------------------------------------------
// 2. Decide
// ---------------------------------------------------------------------------
void runAnalysis() {
  if (!haveReading) return;
  plant::Current cur{(double)latest.temperature, (double)latest.humidity,
                     (double)latest.soil_moisture};
  // Without the real time we can't tell which logs are from the last 7 days,
  // so we decide from the current values only (same as an empty history).
  static const std::vector<plant::HistoryLog> none;
  const bool useHistory = timeValid() && historyLoaded;
  plant::Result r = plant::analyzePlant(cur, useHistory ? history : none,
                                        useHistory ? nowSec() : 0, currentLed);

  if (r.heat_stress_hours_7d != result.heat_stress_hours_7d ||
      r.soil_drying_rate_per_day != result.soil_drying_rate_per_day)
    summaryDirty = true;
  result = r;

  if (r.led_status != currentLed) {
    Serial.printf("[logic] status %d -> %d (%s)\n", currentLed, r.led_status, r.reasons.c_str());
    currentLed = r.led_status;
    sendCommand(currentLed);
    currentDirty = true;  // upload the new led_status right away
    lastCurrentUploadMs = 0;
  }
}

// ---------------------------------------------------------------------------
// 1. UART input (from the STM32 or typed in the Serial Monitor)
// ---------------------------------------------------------------------------
// Last good temperature/humidity, used when the STM32's DHT11 read fails.
bool haveGoodTH = false;
int lastGoodTemp = 0, lastGoodHum = 0;

void onPacket(const SensorPacket& raw, const char* source) {
  SensorPacket p = raw;
  if (isDhtError(raw)) {
    // P1's STM32 sends T0H0 on a DHT11 error. Don't treat it as 0 C / 0 %RH:
    // that would pull the hourly average down and show 0 C on the website.
    if (!haveGoodTH) {
      Serial.printf("[%s] DHT11 read error (T0 H0) and no earlier reading: packet skipped\n", source);
      return;
    }
    p.temperature = lastGoodTemp;
    p.humidity = lastGoodHum;
    Serial.printf("[%s] DHT11 read error (T0 H0): using last good T=%d H=%d\n", source,
                  lastGoodTemp, lastGoodHum);
  } else {
    haveGoodTH = true;
    lastGoodTemp = p.temperature;
    lastGoodHum = p.humidity;
  }

  latest = p;
  haveReading = true;
  latestSource = source;
  sumTemp += p.temperature;
  sumHum += p.humidity;
  sumSoil += p.soil_moisture;
  sampleCount++;
  currentDirty = true;
  Serial.printf("[%s] T=%d H=%d S=%d L=%d\n", source, p.temperature, p.humidity,
                p.soil_moisture, p.led_status);
  runAnalysis();
}

void printStatus() {
  Serial.println(F("---------------- status ----------------"));
  Serial.printf("WiFi   : %s  IP=%s  RSSI=%d dBm\n", online() ? "connected" : "DISCONNECTED",
                WiFi.localIP().toString().c_str(), WiFi.RSSI());
  if (timeValid()) Serial.printf("Time   : %s (UNIX %lld)\n", logKey(nowSec()).c_str(), (long long)nowSec());
  else Serial.println(F("Time   : not synced yet (waiting for NTP)"));
  Serial.printf("Firebase: %s  root=\"%s\"\n", fb.ready() ? "signed in" : "NOT signed in", FB_ROOT);
  if (haveReading)
    Serial.printf("Reading: T=%d H=%d S=%d (STM32 L=%d) from %s\n", latest.temperature,
                  latest.humidity, latest.soil_moisture, latest.led_status, latestSource);
  else
    Serial.println(F("Reading: none yet"));
  Serial.printf("History: %u logs in last 7 days (loaded=%d)\n", (unsigned)history.size(), historyLoaded);
  Serial.printf("Trend  : heat_stress=%d h  drying 7d=%.1f %%/day  recent=%.1f %%/day  wet streak=%d h\n",
                result.heat_stress_hours_7d, result.soil_drying_rate_per_day,
                result.recent_drying_rate_per_day, result.overwatered_streak_hours);
  Serial.printf("Status : LED %d  water=%d shade=%d  (%s)\n", currentLed, result.recommend_water,
                result.recommend_shade, result.reasons.c_str());
  Serial.printf("Hourly : %d samples collected for the next log\n", sampleCount);
  Serial.printf("Sim    : %s\n", simAuto ? "ON" : "off");
  Serial.println(F("----------------------------------------"));
}

void printHelp() {
  Serial.println(F("Commands (type in Serial Monitor, line ending = Newline):"));
  Serial.println(F("  T35H40S25L3E  inject a packet as if it came from the STM32"));
  Serial.println(F("  sim on|off    generate a fake packet every 5 s"));
  Serial.println(F("  status        show WiFi / time / Firebase / analysis"));
  Serial.println(F("  refresh       download /history_logs again and re-analyze"));
  Serial.println(F("  log           write a /history_logs entry now"));
  Serial.println(F("  help          this text"));
}

void onConsoleLine(String line) {
  line.trim();
  if (line.length() == 0) return;
  SensorPacket p;
  if (line[0] == 'T' && parseSensorPacket(line.c_str(), p)) return onPacket(p, "console");
  if (line == "status") return printStatus();
  if (line == "help") return printHelp();
  if (line == "sim on") { simAuto = true; Serial.println(F("[sim] ON")); return; }
  if (line == "sim off") { simAuto = false; Serial.println(F("[sim] off")); return; }
  if (line == "refresh") { historyNeedsFetch = true; Serial.println(F("[fb] history refresh queued")); return; }
  if (line == "log") { forceLogNow = true; Serial.println(F("[fb] history log queued")); return; }
  Serial.printf("? unknown or invalid: \"%s\" (type help)\n", line.c_str());
}

void readInputs() {
  while (Serial1.available()) {
    if (uartLine.push((char)Serial1.read())) {
      SensorPacket p;
      if (parseSensorPacket(uartLine.line(), p)) onPacket(p, "stm32");
      else Serial.printf("[stm32] ignored bad line: \"%s\"\n", uartLine.line());
    }
  }
  while (Serial.available()) {
    if (consoleLine.push((char)Serial.read())) onConsoleLine(String(consoleLine.line()));
  }
}

// Fake packets for testing without the STM32: a soil that dries out over
// time and gets watered, and a temperature that rises and falls.
void simulate() {
  if (!simAuto || millis() - lastSimMs < SIM_PACKET_INTERVAL_MS) return;
  lastSimMs = millis();
  static float soil = 60, phase = 0;
  phase += 0.15f;
  soil -= 0.8f + random(0, 100) / 100.0f;
  if (soil < 25) soil = 85;  // "watering"
  SensorPacket p;
  p.temperature = (int)(31 + 5 * sinf(phase) + random(-1, 2));
  p.humidity = (int)(55 - 15 * sinf(phase));
  p.soil_moisture = (int)soil;
  p.led_status = 0;
  onPacket(p, "sim");
}

// ---------------------------------------------------------------------------
// 4. Cloud
// ---------------------------------------------------------------------------
void maintainWifi() {
  if (online() || millis() - lastWifiTryMs < 10000) return;
  lastWifiTryMs = millis();
  Serial.println(F("[wifi] not connected, retrying..."));
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// Download /history_logs, keep the last 7 days, and delete (or list) older ones.
bool fetchHistory() {
  String body;
  if (!fb.get(fbPath("history_logs"), body)) return false;
  lastHistoryFetchMs = millis();

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  body = "";  // free the memory early
  if (err) {
    Serial.printf("[fb] history JSON error: %s\n", err.c_str());
    return false;
  }

  const int64_t from = nowSec() - plant::WINDOW_SECONDS;
  history.clear();
  JsonDocument stale;  // {"<old key>": null, ...} -> PATCH deletes them all at once
  int staleCount = 0;
  for (JsonPair kv : doc.as<JsonObject>()) {
    JsonObject o = kv.value().as<JsonObject>();
    if (o.isNull() || !o["timestamp"].is<double>()) continue;  // skip broken entries
    plant::HistoryLog l;
    l.temp = o["temp"] | 0.0;
    l.hum = o["hum"] | 0.0;
    l.soil = o["soil"] | 0.0;
    l.timestamp = o["timestamp"].as<long long>();
    if (l.timestamp < from) {
      if (staleCount < 200) stale[kv.key()] = nullptr;  // max 200 per run
      staleCount++;
    } else {
      history.push_back(l);
    }
  }
  historyLoaded = true;
  historyNeedsFetch = false;  // may be set again below if old logs remain
  Serial.printf("[fb] history: %u logs in the last 7 days, %d older\n",
                (unsigned)history.size(), staleCount);

  if (staleCount > 0) {
    if (DELETE_OLD_LOGS) {
      String json;
      serializeJson(stale, json);
      if (fb.patch(fbPath("history_logs"), json)) {
        Serial.printf("[fb] deleted %d logs older than 7 days\n", staleCount > 200 ? 200 : staleCount);
        if (staleCount > 200) historyNeedsFetch = true;  // more left: run again (15 s later)
      }
    } else {
      Serial.println(F("[fb] (dry run) DELETE_OLD_LOGS=false, old logs kept"));
    }
  }
  summaryDirty = true;
  runAnalysis();
  return true;
}

// Write the average of the last hour as one /history_logs entry.
void writeHistoryLog(int64_t ts) {
  if (sampleCount == 0) {
    Serial.println(F("[fb] no readings this hour, no log written"));
    return;
  }
  plant::HistoryLog l;
  l.temp = plant::round1(sumTemp / sampleCount);
  l.hum = plant::round1(sumHum / sampleCount);
  l.soil = plant::round1(sumSoil / sampleCount);
  l.timestamp = ts;

  JsonDocument doc;
  doc["temp"] = l.temp;
  doc["hum"] = l.hum;
  doc["soil"] = l.soil;
  doc["timestamp"] = (long long)ts;
  String json;
  serializeJson(doc, json);
  String key = logKey(ts);
  if (fb.put(fbPath("history_logs/") + key, json)) {
    Serial.printf("[fb] history_logs/%s = %s (%d samples)\n", key.c_str(), json.c_str(), sampleCount);
    sumTemp = sumHum = sumSoil = 0;
    sampleCount = 0;
    history.push_back(l);      // use the new log right away...
    historyNeedsFetch = true;  // ...and download again soon to clean up old logs
    runAnalysis();
  }
}

void uploadCurrent() {
  JsonDocument doc;
  doc["temperature"] = latest.temperature;
  doc["humidity"] = latest.humidity;
  doc["soil_moisture"] = latest.soil_moisture;
  doc["led_status"] = currentLed;              // number 0-4 (D2)
  doc["recommend_water"] = result.recommend_water;
  doc["recommend_shade"] = result.recommend_shade;
  doc["updated_at"] = (long long)nowSec();      // UNIX seconds (D4)
  String json;
  serializeJson(doc, json);
  // PATCH (not PUT) so fields owned by others, like action_message, are kept.
  if (fb.patch(fbPath("current_status"), json)) {
    currentDirty = false;
    Serial.printf("[fb] current_status <- %s\n", json.c_str());
  }
  lastCurrentUploadMs = millis();
}

void uploadSummary() {
  JsonDocument doc;
  doc["heat_stress_hours_7d"] = result.heat_stress_hours_7d;
  doc["soil_drying_rate_per_day"] = result.soil_drying_rate_per_day;
  String json;
  serializeJson(doc, json);
  // PATCH only our two fields; min/max/avg belong to the web (D3).
  if (fb.patch(fbPath("weekly_summary"), json)) {
    summaryDirty = false;
    Serial.printf("[fb] weekly_summary <- %s\n", json.c_str());
  }
}

// At most ONE network job per loop(), so UART bytes are read often.
void cloudTick() {
  if (!online() || !timeValid() || !fb.ready()) return;

  // a) history: first time, after each log, and once per hour
  if (historyNeedsFetch || millis() - lastHistoryFetchMs > HISTORY_REFRESH_MS) {
    static uint32_t lastTry = 0;
    if (lastTry == 0 || millis() - lastTry > 15000) {  // don't hammer on errors
      lastTry = millis();
      fetchHistory();
      return;
    }
  }

  // b) one history log when a new hour (slot) begins
  const int64_t slot = nowSec() / LOG_INTERVAL_SEC;
  if (currentSlot < 0) currentSlot = slot;  // first sync: start collecting
  if (slot != currentSlot || forceLogNow) {
    const int64_t ts = forceLogNow ? nowSec() : slot * LOG_INTERVAL_SEC;
    currentSlot = slot;
    forceLogNow = false;
    writeHistoryLog(ts);
    return;
  }

  // c) current values, rate-limited
  if (haveReading && currentDirty && millis() - lastCurrentUploadMs >= CURRENT_UPLOAD_INTERVAL_MS) {
    uploadCurrent();
    return;
  }

  // d) trend numbers
  if (haveReading && summaryDirty && historyLoaded) uploadSummary();
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(CONSOLE_BAUD);
  Serial1.setRxBufferSize(1024);  // room for packets while an HTTPS call blocks
  Serial1.begin(STM32_UART_BAUD, SERIAL_8N1, STM32_UART_RX_PIN, STM32_UART_TX_PIN);
  delay(1500);  // give the USB Serial Monitor time to attach
  Serial.println(F("\n=== P2 ESP32-S3 bridge: Smart Plant Care ==="));
  printHelp();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiTryMs = millis();
  Serial.printf("[wifi] connecting to \"%s\"...\n", WIFI_SSID);

  // NTP runs in the background; timeValid() turns true once it answers.
  configTzTime(TZ_BANGKOK, NTP_SERVER_1, NTP_SERVER_2);
  fb.begin(FIREBASE_API_KEY, FIREBASE_DB_URL, FIREBASE_USER_EMAIL, FIREBASE_USER_PASSWORD);
}

void loop() {
  static bool wasOnline = false, hadTime = false;
  if (online() != wasOnline) {
    wasOnline = online();
    if (wasOnline) Serial.printf("[wifi] connected, IP %s\n", WiFi.localIP().toString().c_str());
    else Serial.println(F("[wifi] lost connection"));
  }
  if (!hadTime && timeValid()) {
    hadTime = true;
    Serial.printf("[time] NTP synced: %s Bangkok\n", logKey(nowSec()).c_str());
  }

  readInputs();
  simulate();
  maintainWifi();
  cloudTick();

  // gap C1: resend the status every 5 min so the STM32 knows the ESP32 is alive
  if (currentLed != plant::NO_PREV_LED && millis() - lastCommandMs >= COMMAND_RESEND_MS)
    sendCommand(currentLed);

  delay(5);
}
