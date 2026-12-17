/*
 * Home Manager - a debugging dashboard for the home automation devices
 *
 * The other devices run on their own and each has its own HTTP console. This
 * board collects their state onto one page at http://<MDNS_HOSTNAME>.local/.
 * It only reads from them; it never sends commands.
 *
 * The board polls each device itself and serves the latest reading as JSON,
 * so the browser only ever talks to this board (no CORS, and no need for the
 * phone or laptop to resolve every device's .local name).
 *
 * Devices so far:
 *   Bed occupancy (github.com/TravisLlado/bed-occupancy): GET BED_STATE_URL
 *   every BED_POLL_INTERVAL_MS, served at GET /api/bed.
 *
 * Firmware updates go over WiFi with ArduinoOTA (see OTA_CONFIRM_MS).
 */

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <HTTPClient.h>
#include <esp_ota_ops.h>
#include <ESPAsyncWebServer.h>
#include "config.h"
#include "credentials.h"
#include "index_html.h"

// ============================================================================
// State
// ============================================================================

// OTA rollback: tell the Arduino core not to mark a new firmware good at
// boot; loop() does it after OTA_CONFIRM_MS.
extern "C" bool verifyRollbackLater() { return true; }
static bool g_otaConfirmed {false};

// Latest bed reading. Written by loop(), read by the HTTP handler on the
// AsyncTCP task, so it's copied under a lock.
struct BedSnapshot {
  bool     have;        // a good reading has been received since boot
  bool     left;        // last good reading
  bool     right;
  uint32_t lastOkMs;    // millis() of the last good reading
  char     error[40];   // why the most recent poll failed, "" if it didn't
};
static portMUX_TYPE s_bedMux = portMUX_INITIALIZER_UNLOCKED;
static BedSnapshot  s_bed {};

AsyncWebServer server(SERVER_PORT);

// ============================================================================
// Bed occupancy sensor
// ============================================================================

// Parse a top-level boolean field (e.g. "left":true) out of the sensor's flat,
// fixed-format JSON object.
static bool jsonBool(const String& body, const char* key, bool& out) {
  const String pattern{String("\"") + key + "\":"};
  const int start{body.indexOf(pattern)};
  if (start < 0) return false;
  const int i{start + static_cast<int>(pattern.length())};
  if (body.startsWith("true", i))  { out = true;  return true; }
  if (body.startsWith("false", i)) { out = false; return true; }
  return false;
}

static void setBedError(const char* error) {
  portENTER_CRITICAL(&s_bedMux);
  strlcpy(s_bed.error, error, sizeof(s_bed.error));
  portEXIT_CRITICAL(&s_bedMux);
}

// GET the sensor's state and store it. Blocks up to BED_HTTP_TIMEOUT_MS (plus
// the mDNS lookup), which only delays loop(); the web server runs on its own
// task.
static void pollBed() {
  HTTPClient http;
  http.setTimeout(BED_HTTP_TIMEOUT_MS);
  http.setConnectTimeout(BED_HTTP_TIMEOUT_MS);
  if (!http.begin(BED_STATE_URL)) {
    setBedError("bad URL");
    return;
  }

  const int code{http.GET()};
  if (code != 200) {
    // 503 = sensor still starting; negative = HTTPClient error (unreachable etc.)
    char error[sizeof(s_bed.error)];
    if (code < 0) {
      snprintf(error, sizeof(error), "%s", HTTPClient::errorToString(code).c_str());
    } else {
      snprintf(error, sizeof(error), "HTTP %d", code);
    }
    http.end();
    setBedError(error);
    return;
  }
  const String body{http.getString()};
  http.end();

  bool left, right;
  if (!jsonBool(body, "left", left) || !jsonBool(body, "right", right)) {
    setBedError("bad response body");
    return;
  }

  portENTER_CRITICAL(&s_bedMux);
  s_bed.have     = true;
  s_bed.left     = left;
  s_bed.right    = right;
  s_bed.lastOkMs = millis();
  s_bed.error[0] = '\0';
  portEXIT_CRITICAL(&s_bedMux);
}

// ============================================================================
// HTTP
// ============================================================================

// GET /api/bed. Runs on the AsyncTCP task.
//   {"have":true,"fresh":true,"left":false,"right":true,"ageMs":420,"error":""}
//   have:  a good reading has been received since boot (left/right are
//          meaningless until then)
//   fresh: the last good reading is under BED_STALE_MS old
//   ageMs: age of the last good reading, null if none
//   error: why the most recent poll failed, "" if it succeeded
static void handleBed(AsyncWebServerRequest* request) {
  BedSnapshot s;
  portENTER_CRITICAL(&s_bedMux);
  s = s_bed;
  portEXIT_CRITICAL(&s_bedMux);

  const uint32_t age{millis() - s.lastOkMs};
  char ageJson[12];
  if (s.have) {
    snprintf(ageJson, sizeof(ageJson), "%lu", (unsigned long)age);
  } else {
    snprintf(ageJson, sizeof(ageJson), "null");
  }

  char body[192];
  snprintf(body, sizeof(body),
           "{\"have\":%s,\"fresh\":%s,\"left\":%s,\"right\":%s,\"ageMs\":%s,\"error\":\"%s\"}",
           s.have ? "true" : "false", (s.have && age < BED_STALE_MS) ? "true" : "false",
           s.left ? "true" : "false", s.right ? "true" : "false", ageJson, s.error);

  AsyncWebServerResponse* response{request->beginResponse(200, "application/json", body)};
  response->addHeader("Cache-Control", "no-store");
  request->send(response);
}

static void handleIndex(AsyncWebServerRequest* request) {
  request->send(200, "text/html", INDEX_HTML);
}

// ============================================================================
// Network
// ============================================================================

// Listen for OTA uploads on <MDNS_HOSTNAME>.local. Our own MDNS.begin()
// already publishes the hostname, so ArduinoOTA's mDNS is turned off.
static void startOta() {
  ArduinoOTA.setHostname(MDNS_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.setMdnsEnabled(false);
  ArduinoOTA.onStart([]() { Serial.println("OTA update starting..."); });
  ArduinoOTA.onEnd([]() { Serial.println("OTA update done, rebooting."); });
  ArduinoOTA.onError([](ota_error_t err) { Serial.printf("OTA error %u\r\n", err); });
  ArduinoOTA.begin();
  Serial.println("OTA ready.");
}

// A new OTA firmware that's run OTA_CONFIRM_MS is good: cancel rollback.
// (Harmless no-op for USB-flashed firmware.)
static void confirmFirmware() {
  if (!g_otaConfirmed && millis() >= OTA_CONFIRM_MS) {
    g_otaConfirmed = true;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
      Serial.println("Firmware confirmed.");
    }
  }
}

// Bring up mDNS, OTA and the web server the first time WiFi connects, and
// re-join if it drops.
static void serviceWifi() {
  static bool          started{false};
  static unsigned long lastCheckMs{0};

  if (!started && WiFi.status() == WL_CONNECTED) {
    started = true;
    if (MDNS.begin(MDNS_HOSTNAME)) {
      MDNS.addService("http", "tcp", SERVER_PORT);
    } else {
      Serial.println("mDNS failed");
    }
    startOta();
    server.begin();
    Serial.printf("Dashboard: http://%s.local/  (http://%s/)\r\n", MDNS_HOSTNAME,
                  WiFi.localIP().toString().c_str());
  }

  const unsigned long now{millis()};
  if (now - lastCheckMs >= WIFI_CHECK_INTERVAL_MS) {
    lastCheckMs = now;
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi lost, reconnecting...");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  }
}

// ============================================================================
// Setup / loop
// ============================================================================

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.println("\r\n\r\nHome Manager");

  setBedError("no reading yet");

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(MDNS_HOSTNAME);

  // Give the station an IPv6 link-local address once it joins, so mDNS can
  // answer AAAA queries. Without one, macOS waits ~5 s for an AAAA answer on
  // every home.local lookup.
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t) { WiFi.enableIpV6(); },
               ARDUINO_EVENT_WIFI_STA_CONNECTED);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  server.on("/", HTTP_GET, handleIndex);
  server.on("/api/bed", HTTP_GET, handleBed);
}

void loop() {
  static uint32_t lastBedPollMs{0};

  serviceWifi();
  ArduinoOTA.handle();
  confirmFirmware();

  if (WiFi.status() == WL_CONNECTED && millis() - lastBedPollMs >= BED_POLL_INTERVAL_MS) {
    lastBedPollMs = millis();
    pollBed();
  }

  delay(10);
}
