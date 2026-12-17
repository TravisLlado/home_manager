# Home Manager

A debugging dashboard for my home automation devices, served by an ESP32-C3 SuperMini at **http://home.local/**.

The devices each run on their own and have their own HTTP consoles. This board pulls their state together into one mostly graphical page. It only reads from the devices and never sends them commands.

## Devices

| Device | Source | Read from | Shown as |
|---|---|---|---|
| Bed occupancy | [bed-occupancy](https://github.com/TravisLlado/bed-occupancy) | `GET http://bedoccupancy.local/state`, every second | A bed seen from above, head at the top. White outline; each half is filled white while that side is occupied, black while empty |

If the board has no reading less than 5 s old, the bed turns grey and dashed, and a line under it says why (for example, the sensor is unreachable).

## How it works

The board polls each device itself and keeps the latest reading. The page only talks to the board:

- `GET /`: the dashboard page (in `src/index_html.h`). It polls `/api/bed` once a second.
- `GET /api/bed`: `{"have":true,"fresh":true,"left":false,"right":true,"ageMs":420,"error":""}`

| Field | Meaning |
|---|---|
| `have` | A good reading has been received since boot. `left` and `right` mean nothing until it's true |
| `fresh` | The last good reading is under 5 s old (`BED_STALE_MS`) |
| `left`, `right` | Each side's occupancy in the last good reading |
| `ageMs` | Age of the last good reading, `null` if there isn't one |
| `error` | Why the most recent poll failed, `""` if it succeeded |

Because the board does the polling, the browser needs no CORS headers on the devices and doesn't have to resolve every device's `.local` name.

## Building

PlatformIO, board `adafruit_qtpy_esp32c3` (works for the SuperMini).

WiFi and OTA credentials come from a `credentials.h` that isn't in this repo. Put it in the folder named by the `CREDENTIALS_INCLUDE` environment variable:

```cpp
#pragma once
constexpr const char* WIFI_SSID     = "...";
constexpr const char* WIFI_PASSWORD = "...";
constexpr const char* OTA_PASSWORD  {"..."};
```

The first upload has to go over USB:

```sh
pio run -t upload_usb
```

After that, uploads go over WiFi to `home.local` (`pio run -t upload`, or Custom > "Upload OTA" in the PlatformIO sidebar). A new firmware that reboots within 60 s of starting is rolled back.
