#pragma once
// Earthquake.h — USGS live earthquake tracker for CYD
//
// Data source: USGS Earthquake Hazards Program FDSN Event Web Service
//   https://earthquake.usgs.gov/fdsnws/event/1/
//   Free, no API key required.
//
// Requires: HTTPS.h (included in main.cpp before this header)
//           PNG.h   (included in main.cpp before this header)

#include <ArduinoJson.h>
#include <math.h>
#include "PNG.h"

extern Arduino_GFX *gfx;

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------
#define EQ_REFRESH_INTERVAL  (5UL * 60UL * 1000UL)  // 5 minutes
#define EQ_MAX_EVENTS        50

// ---------------------------------------------------------------------------
// Earthquake event record
// ---------------------------------------------------------------------------
struct EQEvent {
  float   lat, lon, mag;
  int16_t depth_km;
  char    place[52];
};

static EQEvent   eq_world[EQ_MAX_EVENTS];
static int       eq_world_count   = 0;
static unsigned long eq_world_ms  = 0;   // millis() when last fetched

static EQEvent   eq_region[EQ_MAX_EVENTS];
static int       eq_region_count  = 0;
static unsigned long eq_region_ms = 0;

// ---------------------------------------------------------------------------
// Color by magnitude
// ---------------------------------------------------------------------------
static uint16_t eq_color(float mag) {
  if (mag < 3.5f) return 0xC618;  // light gray  — minor
  if (mag < 5.0f) return 0xFFE0;  // yellow      — light
  if (mag < 6.0f) return 0xFD20;  // orange      — moderate
  if (mag < 7.0f) return 0xF800;  // red         — strong
  return 0xF81F;                   // magenta     — major/great
}

// Circle radius grows with magnitude
static int eq_radius(float mag) {
  int r = (int)(mag - 1.5f);
  return constrain(r, 1, 9);
}

// ---------------------------------------------------------------------------
// Map a lat/lon to display pixel within a WMS bounding box.
// Display map area: x=[0,319], y=[20,239]
// ---------------------------------------------------------------------------
static bool eq_latlonToPixel(float plat, float plon,
                              float minLon, float maxLon,
                              float minLat, float maxLat,
                              int &px, int &py) {
  px = (int)((plon - minLon) / (maxLon - minLon) * 320.0f);
  py = 20 + (int)((maxLat - plat) / (maxLat - minLat) * 220.0f);
  return (px >= 0 && px <= 319 && py >= 20 && py <= 239);
}

// ---------------------------------------------------------------------------
// PNGdec row callback — draws WMS background to display (rows 20-239)
// ---------------------------------------------------------------------------
static int eq_PNGDraw(PNGDRAW *pDraw) {
  uint16_t lineBuffer[320];
  png.getLineAsRGB565(pDraw, lineBuffer, PNG_RGB565_BIG_ENDIAN, 0xffffffff);
  gfx->draw16bitBeRGBBitmap(0, 20 + pDraw->y, lineBuffer, pDraw->iWidth, 1);
  return 1;
}

// ---------------------------------------------------------------------------
// Build NOAA GeoServer WMS URL for the geopolitical (borders/coastlines) layer
// ---------------------------------------------------------------------------
static void eq_buildMapUrl(char *buf, size_t buflen,
                           float minLon, float minLat,
                           float maxLon, float maxLat) {
  snprintf(buf, buflen,
    "https://opengeo.ncep.noaa.gov/geoserver/ows"
    "?service=WMS&VERSION=1.1.1&REQUEST=GetMap"
    "&FORMAT=image/png8&WIDTH=320&HEIGHT=220"
    "&SRS=EPSG:4326&LAYERS=geopolitical"
    "&BGCOLOR=0x0D1B2A"
    "&BBOX=%.3f,%.3f,%.3f,%.3f",
    minLon, minLat, maxLon, maxLat);
}

// ---------------------------------------------------------------------------
// Fetch and render a WMS background map, then free the buffer
// Returns true on success
// ---------------------------------------------------------------------------
static bool eq_drawMapBackground(float minLon, float minLat,
                                  float maxLon, float maxLat) {
  char url[320];
  eq_buildMapUrl(url, sizeof(url), minLon, minLat, maxLon, maxLat);

  https_get_response_buf(url);
  if (!https_response_buf || https_response_len == 0) {
    // Fallback: solid dark navy background
    gfx->fillRect(0, 20, 320, 220, 0x0864);
    if (https_response_buf) { free(https_response_buf); https_response_buf = nullptr; }
    return false;
  }

  gfx->fillRect(0, 20, 320, 220, 0x0864);
  if (png.openRAM(https_response_buf, https_response_len, eq_PNGDraw) == PNG_SUCCESS) {
    png.decode(NULL, 0);
    png.close();
  }
  free(https_response_buf);
  https_response_buf = nullptr;
  return true;
}

// ---------------------------------------------------------------------------
// Parse USGS GeoJSON — populate events[], return count
// ---------------------------------------------------------------------------
static int eq_parseJSON(const uint8_t *buf, int len,
                         EQEvent *events, int maxEvents) {
  // Filter: keep only what we need — reduces JsonDocument memory by ~90%
  StaticJsonDocument<256> filter;
  filter["features"][0]["properties"]["mag"]   = true;
  filter["features"][0]["properties"]["place"] = true;
  filter["features"][0]["geometry"]["coordinates"] = true;

  DynamicJsonDocument doc(20 * 1024);  // 20KB heap — sufficient for 50 filtered features
  DeserializationError err = deserializeJson(doc, (const char *)buf, len,
                                             DeserializationOption::Filter(filter));
  if (err) {
    Serial.printf("[EQ] JSON parse error: %s\n", err.c_str());
    return 0;
  }

  int count = 0;
  for (JsonObject feat : doc["features"].as<JsonArray>()) {
    if (count >= maxEvents) break;
    float mag        = feat["properties"]["mag"]   | 0.0f;
    const char *place = feat["properties"]["place"] | "Unknown location";
    JsonArray coords = feat["geometry"]["coordinates"];
    if (coords.isNull() || coords.size() < 2) continue;

    events[count].lon      = coords[0].as<float>();
    events[count].lat      = coords[1].as<float>();
    float depth            = (coords.size() > 2) ? coords[2].as<float>() : 0.0f;
    events[count].depth_km = (int16_t)constrain((int)depth, 0, 30000);
    events[count].mag      = mag;
    strncpy(events[count].place, place, sizeof(events[count].place) - 1);
    events[count].place[sizeof(events[count].place) - 1] = '\0';
    count++;
  }
  return count;
}

// ---------------------------------------------------------------------------
// USGS FDSN query URLs
// ---------------------------------------------------------------------------
static void eq_worldUrl(char *buf, size_t buflen) {
  // 50 most recent M3.0+ earthquakes globally
  snprintf(buf, buflen,
    "https://earthquake.usgs.gov/fdsnws/event/1/query"
    "?format=geojson&minmagnitude=3.0&orderby=time&limit=50");
}

static void eq_regionUrl(char *buf, size_t buflen, float lat, float lon) {
  // 50 most recent M1.5+ earthquakes within ±20° of user
  float span = 20.0f;
  snprintf(buf, buflen,
    "https://earthquake.usgs.gov/fdsnws/event/1/query"
    "?format=geojson&minmagnitude=1.5&orderby=time&limit=50"
    "&minlatitude=%.2f&maxlatitude=%.2f"
    "&minlongitude=%.2f&maxlongitude=%.2f",
    lat - span, lat + span,
    lon - span * 1.5f, lon + span * 1.5f);
}

// ---------------------------------------------------------------------------
// Fetch world earthquake data (M3.0+, global, last 50 by time)
// Caches result in eq_world[]. Returns true if successful.
// ---------------------------------------------------------------------------
bool eq_fetchWorld() {
  char url[256];
  eq_worldUrl(url, sizeof(url));
  Serial.printf("[EQ] World URL: %s\n", url);

  String body = https_get_string(url);
  if (body.isEmpty()) {
    Serial.println("[EQ] World fetch returned empty body");
    return false;
  }

  eq_world_count = eq_parseJSON((const uint8_t *)body.c_str(), body.length(),
                                eq_world, EQ_MAX_EVENTS);
  eq_world_ms = millis();
  Serial.printf("[EQ] World: %d events parsed\n", eq_world_count);
  return true;
}

// ---------------------------------------------------------------------------
// Fetch regional earthquake data (M1.5+ near user)
// Caches result in eq_region[]. Returns true (even 0 quakes is valid).
// ---------------------------------------------------------------------------
bool eq_fetchRegion(float lat, float lon) {
  char url[400];
  eq_regionUrl(url, sizeof(url), lat, lon);
  Serial.printf("[EQ] Region URL: %s\n", url);

  String body = https_get_string(url);
  if (body.isEmpty()) {
    Serial.println("[EQ] Region fetch returned empty body");
    return false;
  }

  eq_region_count = eq_parseJSON((const uint8_t *)body.c_str(), body.length(),
                                 eq_region, EQ_MAX_EVENTS);
  eq_region_ms = millis();
  Serial.printf("[EQ] Region: %d events parsed\n", eq_region_count);
  return true;
}

// ---------------------------------------------------------------------------
// Draw earthquake circles over the already-rendered map
// ---------------------------------------------------------------------------
static void eq_plotCircles(EQEvent *events, int count,
                            float minLon, float maxLon,
                            float minLat, float maxLat) {
  for (int i = count - 1; i >= 0; i--) {   // oldest first so newest renders on top
    int px, py;
    if (!eq_latlonToPixel(events[i].lat, events[i].lon,
                          minLon, maxLon, minLat, maxLat, px, py)) continue;
    int r = eq_radius(events[i].mag);
    uint16_t c = eq_color(events[i].mag);
    if (r <= 1) gfx->drawPixel(px, py, c);
    else        gfx->fillCircle(px, py, r, c);
  }
}

// ---------------------------------------------------------------------------
// Mode 0: World Quake Map
// Fetches/uses cached world data, renders NOAA geopolitical world map background,
// plots earthquake circles, draws legend.
// ---------------------------------------------------------------------------
void eq_displayWorldMap() {
  // World map: ±180° lon, ±70° lat (cuts uninhabited polar ice; fits the display well)
  const float W_MINLON = -180.0f, W_MAXLON = 180.0f;
  const float W_MINLAT =  -70.0f, W_MAXLAT =  70.0f;

  eq_drawMapBackground(W_MINLON, W_MINLAT, W_MAXLON, W_MAXLAT);
  eq_plotCircles(eq_world, eq_world_count,
                 W_MINLON, W_MAXLON, W_MINLAT, W_MAXLAT);

  // Legend (bottom-left, small)
  const struct { uint16_t col; const char *lbl; } legend[] = {
    { 0xC618, "M<3.5" },
    { 0xFFE0, "M3.5" },
    { 0xFD20, "M5.0" },
    { 0xF800, "M6.0" },
    { 0xF81F, "M7.0+" },
  };
  gfx->setTextSize(1);
  int lx = 2, ly = gfx->height() - 28;
  for (int i = 0; i < 5; i++) {
    gfx->fillCircle(lx + 3, ly + 3, 3, legend[i].col);
    gfx->setTextColor(legend[i].col);
    gfx->setCursor(lx + 8, ly - 1);
    gfx->print(legend[i].lbl);
    lx += 56;
  }
}

// ---------------------------------------------------------------------------
// Mode 1: Regional Quake Map
// Shows M1.5+ earthquakes within ±20° of user's location.
// ---------------------------------------------------------------------------
void eq_displayRegionMap(float userLat, float userLon) {
  float latSpan = 15.0f;
  float lonSpan = latSpan * (320.0f / 220.0f) / cosf(userLat * (M_PI / 180.0f));
  // Clamp lon span to sane range
  if (lonSpan > 60.0f) lonSpan = 60.0f;

  float minLat = userLat - latSpan, maxLat = userLat + latSpan;
  float minLon = userLon - lonSpan, maxLon = userLon + lonSpan;
  // Clamp to valid WGS84 range
  minLat = constrain(minLat, -90.0f, 90.0f);
  maxLat = constrain(maxLat, -90.0f, 90.0f);

  eq_drawMapBackground(minLon, minLat, maxLon, maxLat);
  eq_plotCircles(eq_region, eq_region_count, minLon, maxLon, minLat, maxLat);

  // Draw user's location crosshair
  int ux, uy;
  if (eq_latlonToPixel(userLat, userLon, minLon, maxLon, minLat, maxLat, ux, uy)) {
    gfx->drawFastHLine(ux - 8, uy,     17, 0xFD20);  // orange
    gfx->drawFastVLine(ux,     uy - 8, 17, 0xFD20);
    gfx->fillCircle(ux, uy, 2, 0xFD20);
  }

  // Count label bottom-right
  char countLabel[24];
  int n = eq_region_count;
  snprintf(countLabel, sizeof(countLabel), "%d quake%s", n, n == 1 ? "" : "s");
  gfx->setTextSize(1);
  gfx->setTextColor(0xC618);
  gfx->setCursor(gfx->width() - (int)strlen(countLabel) * 6 - 2, gfx->height() - 10);
  gfx->print(countLabel);
}

// ---------------------------------------------------------------------------
// Mode 2: Recent List
// Displays up to 12 most recent events from the world dataset as a text list.
// ---------------------------------------------------------------------------
void eq_displayList() {
  gfx->fillRect(0, 20, 320, 220, RGB565_BLACK);
  gfx->setTextSize(1);

  if (eq_world_count == 0) {
    gfx->setTextColor(0xC618);
    gfx->setCursor(60, 110);
    gfx->print("No earthquake data");
    return;
  }

  // Column header
  gfx->setTextColor(0x4208);  // dim gray
  gfx->setCursor(2, 23);
  gfx->print("MAG  DEP  LOCATION");
  gfx->drawFastHLine(0, 32, 320, 0x2104);

  int y = 36;
  int shown = 0;
  for (int i = 0; i < eq_world_count && shown < 12; i++) {
    EQEvent &e = eq_world[i];
    uint16_t c = eq_color(e.mag);

    // Magnitude (color-coded)
    char magStr[6];
    snprintf(magStr, sizeof(magStr), "M%.1f", e.mag);
    gfx->setTextColor(c);
    gfx->setCursor(2, y);
    gfx->print(magStr);

    // Depth (gray)
    char depStr[7];
    snprintf(depStr, sizeof(depStr), "%3dkm", e.depth_km);
    gfx->setTextColor(0x7BEF);
    gfx->setCursor(34, y);
    gfx->print(depStr);

    // Place — truncate to fit remaining width (~33 chars)
    gfx->setTextColor(RGB565_WHITE);
    gfx->setCursor(76, y);
    char trunc[34];
    strncpy(trunc, e.place, 33);
    trunc[33] = '\0';
    gfx->print(trunc);

    y += 15;
    shown++;
  }
}

// ---------------------------------------------------------------------------
// Mode 3: Biggest Event Detail Card
// Shows a large magnitude display + full location text + depth for the
// highest-magnitude event in the world dataset.
// ---------------------------------------------------------------------------
void eq_displayDetail() {
  gfx->fillRect(0, 20, 320, 220, RGB565_BLACK);

  if (eq_world_count == 0) {
    gfx->setTextColor(0xC618);
    gfx->setCursor(60, 110);
    gfx->print("No earthquake data");
    return;
  }

  // Find the biggest
  int maxIdx = 0;
  for (int i = 1; i < eq_world_count; i++) {
    if (eq_world[i].mag > eq_world[maxIdx].mag) maxIdx = i;
  }
  EQEvent &e = eq_world[maxIdx];
  uint16_t c = eq_color(e.mag);

  // ── Large magnitude badge ─────────────────────────────────────────────────
  char magStr[10];
  snprintf(magStr, sizeof(magStr), "M %.1f", e.mag);
  gfx->setTextSize(4);
  gfx->setTextColor(c);
  int tw = strlen(magStr) * 24;  // textSize=4 → 6px×4=24 wide per char
  gfx->setCursor((320 - tw) / 2, 34);
  gfx->print(magStr);

  // Horizontal divider
  gfx->drawFastHLine(10, 82, 300, 0x2104);

  // ── Location text (word-wrapped) ─────────────────────────────────────────
  gfx->setTextSize(1);
  gfx->setTextColor(RGB565_WHITE);

  const char *p = e.place;
  int y = 90;
  while (*p && y < 190) {
    // Try to fit up to 42 chars on a line, breaking at word boundary
    int lineLen = 0;
    const char *end = p;
    const char *lastSpace = nullptr;
    while (*end && lineLen < 42) {
      if (*end == ' ') lastSpace = end;
      end++;
      lineLen++;
    }
    if (*end && lastSpace) {
      end = lastSpace;
      lineLen = (int)(end - p);
    }
    char line[44];
    strncpy(line, p, lineLen);
    line[lineLen] = '\0';
    gfx->setCursor(10, y);
    gfx->print(line);
    y += 12;
    p = end;
    while (*p == ' ') p++;  // skip leading spaces on next line
  }

  // ── Depth row ─────────────────────────────────────────────────────────────
  gfx->drawFastHLine(10, y + 4, 300, 0x2104);
  y += 10;

  char depStr[40];
  snprintf(depStr, sizeof(depStr), "Depth: %d km", e.depth_km);
  gfx->setTextColor(0x7BEF);
  gfx->setCursor(10, y);
  gfx->print(depStr);

  // ── Rank label ────────────────────────────────────────────────────────────
  char rankStr[40];
  snprintf(rankStr, sizeof(rankStr), "Largest of %d recent M3+ events", eq_world_count);
  gfx->setTextColor(0x4208);
  gfx->setCursor(10, gfx->height() - 22);
  gfx->print(rankStr);
}
