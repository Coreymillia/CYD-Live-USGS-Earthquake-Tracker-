# EarthquakeCYD

A live USGS earthquake tracker for the **CYD (Cheap Yellow Display)** — an ESP32-based 320×240 TFT touchscreen board. Fetches real-time earthquake data from the USGS every 5 minutes and displays it across four interactive modes.

No API key required. No cloud service. Just WiFi.

---

## Screenshots

| Regional Map (M1.5+) | Recent List | Biggest Event |
|---|---|---|
| ![Regional Map](IMG_20260315_133819.jpg) | ![Recent List](IMG_20260315_133827.jpg) | ![Biggest Event](IMG_20260315_133849.jpg) |

---

## Modes

| # | Mode | Description |
|---|------|-------------|
| 0 | **World Quake Map** | M3.0+ earthquakes plotted on a NOAA geopolitical world map (last 50 events) |
| 1 | **Regional Map** | M1.5+ earthquakes within ±20° of your configured location, with crosshair marker |
| 2 | **Recent List** | Scrollable text list of the 12 most recent M3+ events with magnitude, depth, and location |
| 3 | **Biggest Event** | Large-format detail card for the highest-magnitude event in the current dataset |

All modes show a live UTC clock and a countdown bar indicating time until the next refresh.

### Magnitude color scale
| Color | Magnitude |
|-------|-----------|
| Gray | M < 3.5 |
| Yellow | M 3.5–4.9 |
| Orange | M 5.0–5.9 |
| Red | M 6.0–6.9 |
| Magenta | M 7.0+ |

---

## Hardware

- **ESP32-2432S028R** ("Cheap Yellow Display / CYD")
  - ESP32 dual-core 240 MHz
  - ILI9341 320×240 TFT display
  - XPT2046 resistive touchscreen
  - USB-C or Micro-USB (varies by revision)

---

## Dependencies

Managed via PlatformIO (`platformio.ini`):

| Library | Purpose |
|---------|---------|
| [XPT2046_Touchscreen](https://github.com/PaulStoffregen/XPT2046_Touchscreen) | Touchscreen input |
| [GFX Library for Arduino](https://github.com/moononournation/Arduino_GFX) `1.4.7` | ILI9341 display driver |
| [PNGdec](https://github.com/bitbank2/PNGdec) | Decode NOAA WMS map tiles |
| [ArduinoJson](https://arduinojson.org/) `^6` | Parse USGS GeoJSON responses |

---

## Getting Started

### 1. Clone and open in PlatformIO

```bash
git clone <repo-url>
cd EarthquakeCYD
```

Open the folder in VS Code with the PlatformIO extension, or use the PlatformIO CLI.

> **Display inverted?** Flash the `INVERTEDEarthquakeCYD/` variant instead — it corrects color inversion on certain CYD hardware revisions.

### 2. First boot — WiFi setup portal

On first boot (or when no settings are saved), the device opens a WiFi access point:

- **SSID:** `EarthquakeCYD_Setup`
- Connect with your phone or laptop, then navigate to `http://192.168.4.1`
- Enter your WiFi credentials, latitude, longitude, and preferred default mode
- Settings are saved to NVS (survive power cycles)

### 3. Re-enter setup at any time

Hold the **BOOT button** while powering on, or hold it for **≥ 1.5 seconds** during normal operation.

---

## Controls

### Touchscreen
| Zone | Action |
|------|--------|
| Left 1/3 of screen | Previous mode |
| Right 1/3 of screen | Next mode |

### BOOT Button
| Press | Action |
|-------|--------|
| Short press | Next mode |
| Long press (≥ 1.5s) | Re-open WiFi setup portal |

---

## Data Sources

| Source | Used for |
|--------|----------|
| [USGS Earthquake Hazards Program](https://earthquake.usgs.gov/fdsnws/event/1/) | Live earthquake data (free, no API key) |
| [NOAA GeoServer WMS](https://opengeo.ncep.noaa.gov/geoserver/ows) | Geopolitical map backgrounds (borders, coastlines) |

Data refreshes automatically every **5 minutes**.

---

## Project Structure

```
EarthquakeCYD/
├── src/
│   └── main.cpp          # Entry point, WiFi, loop, mode dispatch
├── include/
│   ├── Earthquake.h      # USGS fetch, JSON parse, all display modes
│   ├── HTTPS.h           # WiFiClientSecure HTTP helpers
│   ├── PNG.h             # PNGdec wrapper
│   ├── Portal.h          # Captive portal, NVS settings
│   └── CYDIdentity.h     # Device identity / OTA stub
├── platformio.ini
└── INVERTEDEarthquakeCYD/  # Variant for hardware-inverted displays
    ├── src/
    ├── include/
    └── platformio.ini
```
