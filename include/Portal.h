#pragma once

#include <Arduino_GFX_Library.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

extern Arduino_GFX *gfx;

// ---------------------------------------------------------------------------
// Mode definitions
// ---------------------------------------------------------------------------
#define EQ_WORLD_MAP    0   // M3+ global quakes on world map
#define EQ_REGION_MAP   1   // M1.5+ local quakes on zoomed regional map
#define EQ_LIST         2   // Recent quake list (text)
#define EQ_DETAIL       3   // Biggest quake detail card
#define NUM_MODES       4

// ---------------------------------------------------------------------------
// Persisted settings
// ---------------------------------------------------------------------------
static char eq_wifi_ssid[64] = "";
static char eq_wifi_pass[64] = "";
static int  eq_mode_idx      = 0;
static char eq_lat[16]       = "";
static char eq_lon[16]       = "";
static bool eq_has_settings  = false;

// ---------------------------------------------------------------------------
// Portal state
// ---------------------------------------------------------------------------
static WebServer *portalServer = nullptr;
static DNSServer *portalDNS    = nullptr;
static bool       portalDone   = false;

// ---------------------------------------------------------------------------
// NVS helpers
// ---------------------------------------------------------------------------
static void eqLoadSettings() {
  Preferences prefs;
  prefs.begin("eqcyd", true);
  String ssid = prefs.getString("ssid", "");
  String pass = prefs.getString("pass", "");
  String lat  = prefs.getString("lat",  "");
  String lon  = prefs.getString("lon",  "");
  eq_mode_idx = prefs.getInt("mode", 0);
  prefs.end();

  eq_mode_idx = constrain(eq_mode_idx, 0, NUM_MODES - 1);
  ssid.toCharArray(eq_wifi_ssid, sizeof(eq_wifi_ssid));
  pass.toCharArray(eq_wifi_pass, sizeof(eq_wifi_pass));
  lat.toCharArray(eq_lat, sizeof(eq_lat));
  lon.toCharArray(eq_lon, sizeof(eq_lon));
  eq_has_settings = (ssid.length() > 0);
}

static void eqSaveSettings(const char *ssid, const char *pass, int mode,
                            const char *lat, const char *lon) {
  Preferences prefs;
  prefs.begin("eqcyd", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.putInt   ("mode", mode);
  prefs.putString("lat",  lat);
  prefs.putString("lon",  lon);
  prefs.end();

  strncpy(eq_wifi_ssid, ssid, sizeof(eq_wifi_ssid) - 1);
  strncpy(eq_wifi_pass, pass, sizeof(eq_wifi_pass) - 1);
  strncpy(eq_lat, lat, sizeof(eq_lat) - 1);
  strncpy(eq_lon, lon, sizeof(eq_lon) - 1);
  eq_mode_idx     = mode;
  eq_has_settings = true;
}

static void eqSaveModeIndex(int mode) {
  Preferences prefs;
  prefs.begin("eqcyd", false);
  prefs.putInt("mode", mode);
  prefs.end();
  eq_mode_idx = mode;
}

// ---------------------------------------------------------------------------
// Portal splash screen
// ---------------------------------------------------------------------------
static void eqShowPortalScreen() {
  gfx->fillScreen(RGB565_BLACK);

  gfx->setTextColor(0xFD20);  // orange
  gfx->setTextSize(2);
  gfx->setCursor(4, 6);
  gfx->print("Setup Mode");

  gfx->setTextSize(1);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setCursor(4, 30);
  gfx->print("1. On your phone/laptop,");
  gfx->setCursor(4, 42);
  gfx->print("   connect to WiFi:");

  gfx->setTextColor(0x07FF);  // cyan
  gfx->setTextSize(2);
  gfx->setCursor(4, 56);
  gfx->print("EarthquakeCYD_Setup");

  gfx->setTextSize(1);
  gfx->setTextColor(RGB565_WHITE);
  gfx->setCursor(4, 78);
  gfx->print("2. Open any browser, go to");
  gfx->setCursor(4, 90);
  gfx->print("   any http:// website.");
  gfx->setCursor(4, 102);
  gfx->print("   (Setup page will pop up.)");

  gfx->setTextColor(0xFFE0);
  gfx->setCursor(4, 118);
  gfx->print("3. Enter WiFi & location,");
  gfx->setCursor(4, 130);
  gfx->print("   then tap  Save & Connect.");

  if (eq_has_settings) {
    gfx->setTextColor(0x07E0);  // green
    gfx->setCursor(4, 152);
    gfx->print("Existing settings found.");
    gfx->setCursor(4, 164);
    gfx->print("Tap 'No Changes' to keep.");
  }
}

// ---------------------------------------------------------------------------
// Web handlers
// ---------------------------------------------------------------------------
static void eqHandleRoot() {
  String html =
    "<!DOCTYPE html><html><head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>EarthquakeCYD Setup</title>"
    "<style>"
    "body{background:#1a0a00;color:#ffaa44;font-family:Arial,sans-serif;"
         "text-align:center;padding:20px;max-width:480px;margin:auto;}"
    "h1{color:#ff6600;font-size:1.6em;margin-bottom:4px;}"
    "p{color:#aa7744;font-size:0.9em;}"
    "label{display:block;text-align:left;margin:14px 0 4px;color:#ffcc88;font-weight:bold;}"
    "input,select{width:100%;box-sizing:border-box;background:#2a1400;color:#ffaa44;"
                 "border:2px solid #884400;border-radius:6px;padding:10px;font-size:1em;}"
    ".btn{display:block;width:100%;padding:14px;margin:10px 0;font-size:1.05em;"
         "border-radius:8px;border:none;cursor:pointer;font-weight:bold;}"
    ".btn-save{background:#441800;color:#ff8800;border:2px solid #cc6600;}"
    ".btn-save:hover{background:#662200;}"
    ".btn-skip{background:#1a1a1a;color:#666666;border:2px solid #333333;}"
    ".btn-skip:hover{background:#222222;color:#aaaaaa;}"
    ".note{color:#553322;font-size:0.82em;margin-top:16px;}"
    "hr{border:1px solid #442200;margin:20px 0;}"
    "</style></head><body>"
    "<h1>&#127758; EarthquakeCYD Setup</h1>"
    "<p>Enter your WiFi and location for live USGS earthquake tracking.</p>"
    "<form method='post' action='/save'>"
    "<label>WiFi Network Name (SSID):</label>"
    "<input type='text' name='ssid' value='";
  html += String(eq_wifi_ssid);
  html += "' placeholder='Your 2.4 GHz WiFi name' maxlength='63' required>"
    "<label>WiFi Password:</label>"
    "<input type='password' name='pass' value='";
  html += String(eq_wifi_pass);
  html += "' placeholder='Leave blank if open network' maxlength='63'>"
    "<label>Default Mode:</label>"
    "<select name='mode'>"
    "<option value='0'";
  if (eq_mode_idx == 0) html += " selected";
  html += ">&#127760; World Quake Map (M3.0+)</option>"
    "<option value='1'";
  if (eq_mode_idx == 1) html += " selected";
  html += ">&#128205; Regional Map (M1.5+ near you)</option>"
    "<option value='2'";
  if (eq_mode_idx == 2) html += " selected";
  html += ">&#128203; Recent Quake List</option>"
    "<option value='3'";
  if (eq_mode_idx == 3) html += " selected";
  html += ">&#128308; Biggest Event Detail</option>"
    "</select>"
    "<label>Latitude (decimal, e.g. 38.8894):</label>"
    "<input type='text' name='lat' value='";
  html += String(eq_lat);
  html += "' placeholder='e.g. 38.8894' maxlength='15'>"
    "<label>Longitude (decimal, e.g. -77.0352):</label>"
    "<input type='text' name='lon' value='";
  html += String(eq_lon);
  html += "' placeholder='e.g. -77.0352' maxlength='15'>"
    "<br>"
    "<button class='btn btn-save' type='submit'>&#128190; Save &amp; Connect</button>"
    "</form>";

  if (eq_has_settings) {
    html += "<hr>"
      "<form method='post' action='/nochange'>"
      "<button class='btn btn-skip' type='submit'>"
      "&#10006; No Changes &mdash; Use Current Settings</button>"
      "</form>";
  }

  html +=
    "<p class='note'>&#9888; ESP32 supports 2.4 GHz WiFi only.</p>"
    "<p class='note'>&#127758; Data from USGS Earthquake Hazards Program (free, no API key).</p>"
    "<p class='note'>Touch left/right on the display to cycle modes.</p>"
    "</body></html>";

  portalServer->send(200, "text/html", html);
}

static void eqHandleSave() {
  String ssid = portalServer->hasArg("ssid") ? portalServer->arg("ssid") : "";
  String pass = portalServer->hasArg("pass") ? portalServer->arg("pass") : "";
  int    mode = portalServer->hasArg("mode") ? portalServer->arg("mode").toInt() : 0;
  String lat  = portalServer->hasArg("lat")  ? portalServer->arg("lat")  : "";
  String lon  = portalServer->hasArg("lon")  ? portalServer->arg("lon")  : "";
  mode = constrain(mode, 0, NUM_MODES - 1);

  if (ssid.length() == 0) {
    portalServer->send(400, "text/html",
      "<html><body style='background:#1a0a00;color:#ff5555;font-family:Arial;"
      "text-align:center;padding:40px'>"
      "<h2>&#10060; SSID cannot be empty!</h2>"
      "<a href='/' style='color:#ff8800'>&#8592; Go Back</a></body></html>");
    return;
  }

  eqSaveSettings(ssid.c_str(), pass.c_str(), mode, lat.c_str(), lon.c_str());

  const char *modeNames[] = {
    "World Quake Map", "Regional Map", "Recent List", "Biggest Event"
  };

  String html =
    "<html><head><meta charset='UTF-8'>"
    "<style>body{background:#1a0a00;color:#ffaa44;font-family:Arial;"
    "text-align:center;padding:40px;}h2{color:#ff6600;}"
    "p{color:#aa7744;}</style></head><body>"
    "<h2>&#9989; Settings Saved!</h2>"
    "<p>Connecting to <b>" + ssid + "</b>...</p>"
    "<p>Default mode: <b>" + String(modeNames[mode]) + "</b></p>"
    "<p>You can close this page and disconnect from <b>EarthquakeCYD_Setup</b>.</p>"
    "<p style='color:#553322;font-size:0.85em'>"
    "Live earthquake data will appear shortly.</p>"
    "</body></html>";
  portalServer->send(200, "text/html", html);

  delay(1500);
  portalDone = true;
}

static void eqHandleNoChange() {
  portalServer->send(200, "text/html",
    "<html><head><meta charset='UTF-8'>"
    "<style>body{background:#1a0a00;color:#ffaa44;font-family:Arial;"
    "text-align:center;padding:40px;}h2{color:#ff6600;}"
    "p{color:#aa7744;}</style></head><body>"
    "<h2>&#128077; No Changes</h2>"
    "<p>Using saved settings. Connecting now.</p>"
    "<p>You can close this page.</p>"
    "</body></html>");
  delay(1500);
  portalDone = true;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------
static void eqInitPortal() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP("EarthquakeCYD_Setup", "");
  delay(500);

  portalDNS    = new DNSServer();
  portalServer = new WebServer(80);

  portalDNS->start(53, "*", WiFi.softAPIP());
  portalServer->on("/",         eqHandleRoot);
  portalServer->on("/save",     HTTP_POST, eqHandleSave);
  portalServer->on("/nochange", HTTP_POST, eqHandleNoChange);
  portalServer->onNotFound(eqHandleRoot);
  portalServer->begin();

  portalDone = false;
  eqShowPortalScreen();

  Serial.printf("[Portal] AP up — connect to EarthquakeCYD_Setup, open %s\n",
                WiFi.softAPIP().toString().c_str());
}

static void eqRunPortal() {
  portalDNS->processNextRequest();
  portalServer->handleClient();
}

static void eqClosePortal() {
  portalServer->stop();
  portalDNS->stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(300);
  delete portalServer; portalServer = nullptr;
  delete portalDNS;    portalDNS    = nullptr;
}
