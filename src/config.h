// config.h ////////////////////////////////////////////////////////////////////

#pragma once

#include <Arduino.h>

// Network /////////////////////////////////////////////////////////////////////

// Dashboard: http://<MDNS_HOSTNAME>.local/
constexpr const char* MDNS_HOSTNAME {"home"};
constexpr uint16_t    SERVER_PORT   {80};

constexpr uint32_t WIFI_CHECK_INTERVAL_MS {60000};  // re-join if disconnected

// Bed occupancy sensor (github.com/TravisLlado/bed-occupancy) /////////////////

// Read only: GET returns {"left":bool,"right":bool,"time":...,...}
constexpr const char* BED_STATE_URL {"http://bedoccupancy.local/state"};

// The sensor updates once per second, so polling faster gains nothing.
constexpr uint32_t BED_POLL_INTERVAL_MS {1000};
constexpr uint32_t BED_HTTP_TIMEOUT_MS  {1500};

// A reading older than this is reported to the page as stale, and the page
// greys the bed out.
constexpr uint32_t BED_STALE_MS {5000};

// Over-the-air updates ////////////////////////////////////////////////////////

// ArduinoOTA listens on <MDNS_HOSTNAME>.local once WiFi joins (password
// OTA_PASSWORD from credentials.h). A newly uploaded firmware must run this
// long before it's marked good; if it crashes or reboots sooner, the
// bootloader rolls back to the previous firmware.
constexpr uint32_t OTA_CONFIRM_MS {60000};

// Serial //////////////////////////////////////////////////////////////////////

constexpr uint32_t SERIAL_BAUD_RATE {115200};

// End of file /////////////////////////////////////////////////////////////////
