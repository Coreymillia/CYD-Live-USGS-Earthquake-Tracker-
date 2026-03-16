// EarthquakeCYD — Live USGS Earthquake Tracker for CYD (Cheap Yellow Display)
//
// Data: USGS Earthquake Hazards Program FDSN Web Service (free, no API key)
//   https://earthquake.usgs.gov/fdsnws/event/1/
//
// Map background: NOAA GeoServer WMS — geopolitical layer (borders, coastlines)
//   https://opengeo.ncep.noaa.gov/geoserver/ows
//
// Modes:
//   0 — World Quake Map   (M3.0+, global, last 50 events)
//   1 — Regional Map      (M1.5+, ±20° of your location, last 50 events)
//   2 — Recent List       (text list of 12 most recent M3+ events)
//   3 — Biggest Event     (detail card for the largest magnitude in dataset)
//
// Setup: First boot opens EarthquakeCYD_Setup WiFi AP for configuration.
//        Hold BOOT button at startup to re-enter setup at any time.
//        Settings (WiFi, lat/lon, default mode) persisted to NVS.
//
// Touch: left 1/3 = prev mode, right 1/3 = next mode
// BOOT:  short press = next mode, long press (≥1.5s) = WiFi setup

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>
#include <math.h>
#include <SPI.h>
#include <XPT2046_Touchscreen.h>

#include "HTTPS.h"
#include "PNG.h"

#include <Arduino_GFX_Library.h>

#define DEVICE_NAME      "INVERTEDEarthquakeCYD"
#define FIRMWARE_VERSION "1.0.0"
#include "CYDIdentity.h"
#include "Portal.h"
#include "Earthquake.h"

// ---------------------------------------------------------------------------
// Display — ILI9341 320×240 landscape, CYD standard SPI pinout
// ---------------------------------------------------------------------------
#define GFX_BL 21

Arduino_DataBus *bus = new Arduino_HWSPI(
    2  /* DC */,
    15 /* CS */,
    14 /* SCK */,
    13 /* MOSI */,
    12 /* MISO */);

Arduino_GFX *gfx = new Arduino_ILI9341(
    bus, GFX_NOT_DEFINED /* RST */, 1 /* rotation: landscape 320×240 */);

// ---------------------------------------------------------------------------
// Touch — XPT2046 on VSPI (CYD standard wiring)
// ---------------------------------------------------------------------------
#define TOUCH_CS  33
#define TOUCH_IRQ 36
SPIClass touchSPI(VSPI);
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

// ---------------------------------------------------------------------------
// Helpers: status bar and UTC timestamp
// ---------------------------------------------------------------------------
void showStatus(const char *msg) {
  gfx->fillRect(0, 0, gfx->width(), 20, RGB565_BLACK);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setTextSize(1);
  gfx->setCursor(4, 6);
  gfx->print(msg);
  Serial.println(msg);
}

void drawTimestamp() {
  struct tm ti;
  if (!getLocalTime(&ti)) return;
  char buf[12];
  strftime(buf, sizeof(buf), "%H:%M UTC", &ti);
  int tw = strlen(buf) * 6;
  int tx = gfx->width() - tw - 3;
  int ty = 6;
  gfx->fillRect(tx - 1, ty - 1, tw + 2, 9, RGB565_BLACK);
  gfx->setTextSize(1);
  gfx->setTextColor(0x4208);  // dim gray — unobtrusive
  gfx->setCursor(tx, ty);
  gfx->print(buf);
}

void showModeStatus() {
  const char *names[] = {
    "World Map (M3+)",
    "Regional Map (M1.5+)",
    "Recent List",
    "Biggest Event"
  };
  showStatus(names[constrain(eq_mode_idx, 0, NUM_MODES - 1)]);
}

// ---------------------------------------------------------------------------
// setup()
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  Serial.println("EarthquakeCYD — Live USGS Earthquake Tracker");

  if (!gfx->begin()) Serial.println("gfx->begin() failed!");
  gfx->fillScreen(RGB565_BLACK);

  gfx->invertDisplay(true);  // Fix for CYDs with inverted display hardware

  pinMode(GFX_BL, OUTPUT);
  digitalWrite(GFX_BL, HIGH);

  pinMode(0, INPUT_PULLUP);  // BOOT button (active LOW)

  // Touch init — XPT2046 on VSPI: CLK=25, MISO=39, MOSI=32, CS=33, IRQ=36
  touchSPI.begin(25, 39, 32, TOUCH_CS);
  ts.begin(touchSPI);
  ts.setRotation(1);

  eqLoadSettings();

  bool showPortal = !eq_has_settings;

  if (!showPortal) {
    showStatus("Hold BOOT to change settings...");
    for (int i = 0; i < 30 && !showPortal; i++) {
      if (digitalRead(0) == LOW) showPortal = true;
      delay(100);
    }
  }

  if (showPortal) {
    eqInitPortal();
    while (!portalDone) { eqRunPortal(); delay(5); }
    eqClosePortal();
  }

  gfx->fillScreen(RGB565_BLACK);
  WiFi.mode(WIFI_STA);
  WiFi.begin(eq_wifi_ssid, eq_wifi_pass);

  int dots = 0;
  unsigned long wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - wifiStart > 30000) {
      char msg[60];
      snprintf(msg, sizeof(msg), "WiFi failed: \"%s\"", eq_wifi_ssid);
      showStatus(msg);
      while (true) delay(1000);
    }
    delay(500);
    char msg[48];
    snprintf(msg, sizeof(msg), "Connecting to WiFi%.*s", (dots % 4) + 1, "....");
    showStatus(msg);
    dots++;
  }
  showStatus("WiFi connected!");
  identityBegin();

  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  delay(600);
}

// ---------------------------------------------------------------------------
// loop()
// ---------------------------------------------------------------------------
static unsigned long last_update = 0;
static unsigned long last_clock  = 0;
static unsigned long lastTouchMs = 0;

void loop() {
  identityHandle();

  // ── BOOT button: short = next mode, long (≥1.5s) = re-open setup ─────────
  if (digitalRead(0) == LOW) {
    delay(50);
    if (digitalRead(0) == LOW) {
      unsigned long pressStart = millis();
      while (digitalRead(0) == LOW) delay(10);
      unsigned long held = millis() - pressStart;

      if (held >= 1500) {
        showStatus("Opening setup...");
        WiFi.disconnect(true);
        delay(500);
        eqInitPortal();
        while (!portalDone) { eqRunPortal(); delay(5); }
        eqClosePortal();
        gfx->fillScreen(RGB565_BLACK);
        WiFi.mode(WIFI_STA);
        WiFi.begin(eq_wifi_ssid, eq_wifi_pass);
        showStatus("Reconnecting...");
        unsigned long t = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t < 30000) delay(500);
        if (WiFi.status() == WL_CONNECTED) showStatus("WiFi connected!");
        last_update = 0;
      } else {
        eq_mode_idx = (eq_mode_idx + 1) % NUM_MODES;
        eqSaveModeIndex(eq_mode_idx);
        showModeStatus();
        last_update = 0;
      }
    }
  }

  // ── Touch: left 1/3 = prev mode, right 1/3 = next mode ──────────────────
  if (ts.tirqTouched() && ts.touched()) {
    if (millis() - lastTouchMs > 400) {
      lastTouchMs = millis();
      TS_Point p  = ts.getPoint();
      int tx = map(p.x, 200, 3900, 0, 320);
      tx = constrain(tx, 0, 319);

      if (tx < 107) {
        eq_mode_idx = (eq_mode_idx + NUM_MODES - 1) % NUM_MODES;
        eqSaveModeIndex(eq_mode_idx);
        showModeStatus();
        last_update = 0;
      } else if (tx > 213) {
        eq_mode_idx = (eq_mode_idx + 1) % NUM_MODES;
        eqSaveModeIndex(eq_mode_idx);
        showModeStatus();
        last_update = 0;
      }
    }
  }

  // ── WiFi auto-reconnect ───────────────────────────────────────────────────
  if (WiFi.status() != WL_CONNECTED) {
    showStatus("WiFi lost - reconnecting...");
    WiFi.reconnect();
    unsigned long t = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t < 15000) delay(500);
    if (WiFi.status() == WL_CONNECTED) { showStatus("WiFi reconnected!"); delay(300); }
  }

  // ── Fetch + render on first load or after refresh interval ───────────────
  if (last_update == 0 || millis() - last_update > EQ_REFRESH_INTERVAL) {

    float userLat = atof(eq_lat);
    float userLon = atof(eq_lon);

    if (eq_mode_idx == EQ_WORLD_MAP) {
      showStatus("Fetching USGS world data...");
      if (!eq_fetchWorld()) {
        showStatus("USGS fetch failed - retry 60s");
        last_update = millis() - EQ_REFRESH_INTERVAL + 60000UL;
        goto done;
      }
      showStatus("Drawing world map...");
      eq_displayWorldMap();

    } else if (eq_mode_idx == EQ_REGION_MAP) {
      showStatus("Fetching USGS regional data...");
      if (!eq_fetchRegion(userLat, userLon)) {
        showStatus("USGS fetch failed - retry 60s");
        last_update = millis() - EQ_REFRESH_INTERVAL + 60000UL;
        goto done;
      }
      showStatus("Drawing regional map...");
      eq_displayRegionMap(userLat, userLon);

    } else if (eq_mode_idx == EQ_LIST) {
      // Use world data (refresh if stale, otherwise reuse cache)
      if (eq_world_ms == 0 || millis() - eq_world_ms > EQ_REFRESH_INTERVAL) {
        showStatus("Fetching USGS world data...");
        if (!eq_fetchWorld()) {
          showStatus("USGS fetch failed - retry 60s");
          last_update = millis() - EQ_REFRESH_INTERVAL + 60000UL;
          goto done;
        }
      }
      eq_displayList();

    } else {  // EQ_DETAIL
      // Use world data (refresh if stale, otherwise reuse cache)
      if (eq_world_ms == 0 || millis() - eq_world_ms > EQ_REFRESH_INTERVAL) {
        showStatus("Fetching USGS world data...");
        if (!eq_fetchWorld()) {
          showStatus("USGS fetch failed - retry 60s");
          last_update = millis() - EQ_REFRESH_INTERVAL + 60000UL;
          goto done;
        }
      }
      eq_displayDetail();
    }

    last_update = millis();
    identity_last_fetch = millis() / 1000UL;
    showModeStatus();
    drawTimestamp();
  }

done:
  // ── Redraw timestamp every minute ────────────────────────────────────────
  if (last_update != 0 && millis() - last_clock > 60000UL) {
    drawTimestamp();
    last_clock = millis();
  }

  // ── Countdown bar: thin line at bottom draining from orange to black ─────
  {
    unsigned long elapsed = (last_update == 0) ? 0 : (millis() - last_update);
    if (elapsed > EQ_REFRESH_INTERVAL) elapsed = EQ_REFRESH_INTERVAL;
    int barW = (int)((long)(EQ_REFRESH_INTERVAL - elapsed) * gfx->width() / EQ_REFRESH_INTERVAL);
    gfx->drawFastHLine(0,    gfx->height() - 1, barW,                0xFD20);  // orange
    gfx->drawFastHLine(barW, gfx->height() - 1, gfx->width() - barW, RGB565_BLACK);
  }

  delay(50);
}
