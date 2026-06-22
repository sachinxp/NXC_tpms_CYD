// =============================================================================
//  ui.cpp — Immediate-ish UI for the 320x240 landscape CYD.
//
//  One current screen at a time. On entry a screen does a full redraw; the
//  dashboard then live-updates only the tiles whose displayed content changed
//  (avoids flicker). Touch is edge-detected into single taps and dispatched to
//  the current screen's handler.
// =============================================================================
#include "ui.h"
#include "display.h"
#include "storage.h"
#include "ble_tpms.h"
#include "logic.h"
#include "alarm.h"
#include "hardware.h"
#include "webconfig.h"
#include <Arduino.h>
#include <stdio.h>

// ---------------------------------------------------------------------------
//  Screens
// ---------------------------------------------------------------------------
enum Screen : uint8_t {
  SCR_DASH, SCR_DETAIL, SCR_SCAN, SCR_PICK,
  SCR_SETTINGS, SCR_THRESH, SCR_UNITS, SCR_BRIGHT, SCR_TIMEOUTS,
  SCR_SENSORS, SCR_PACKET, SCR_ABOUT
};

static Screen  s_screen   = SCR_DASH;
static bool    s_full     = true;        // force full redraw of current screen
static int     s_detailPos = 0;          // tyre index for SCR_DETAIL
static char    s_pickMac[18] = {0};      // MAC chosen on the scan screen
static uint32_t s_lastDynamic = 0;       // throttle live updates

// ---------------------------------------------------------------------------
//  Geometry
// ---------------------------------------------------------------------------
#define TOPBAR_H   26
#define GEAR_X     (SCREEN_W - 28)
#define GEAR_W     28

struct Rect { int x, y, w, h; };
static bool inRect(const Rect& r, int x, int y) {
  return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

// 2x2 tile rects + spare
static const Rect TILE[4] = {
  {  8, 34, 148, 77 }, { 164, 34, 148, 77 },
  {  8,119, 148, 77 }, { 164,119, 148, 77 },
};
static const Rect SPARE_TILE = { 8, 204, 304, 28 };
static const uint8_t TILE_POS[4] = { FRONT_LEFT, FRONT_RIGHT, REAR_LEFT, REAR_RIGHT };

// ---------------------------------------------------------------------------
//  Text helpers (transparent text; caller pre-fills the region)
// ---------------------------------------------------------------------------
static void text(const char* s, int x, int y, const lgfx::IFont* font,
                 float size, uint16_t fg, textdatum_t datum) {
  tft.setFont(font);
  tft.setTextSize(size);
  tft.setTextDatum(datum);
  tft.setTextColor(fg);
  tft.drawString(s, x, y);
}

static void fmtPressure(float psi, char* buf, size_t n) {
  if (g_settings.unitBar) snprintf(buf, n, "%.2f", psiToBar(psi));
  else                    snprintf(buf, n, "%d", (int)lround(psi));
}
static const char* pUnit() { return g_settings.unitBar ? "BAR" : "PSI"; }
static void fmtTemp(int c, char* buf, size_t n) {
  if (g_settings.unitFahr) snprintf(buf, n, "%d`F", (int)lround(cToF((float)c)));
  else                     snprintf(buf, n, "%d`C", c);
}

// ---------------------------------------------------------------------------
//  Shared widgets
// ---------------------------------------------------------------------------
static void drawButton(const Rect& r, const char* label, uint16_t bg,
                       uint16_t fg, bool border = true) {
  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, bg);
  if (border) tft.drawRoundRect(r.x, r.y, r.w, r.h, 6, Theme::LINE);
  text(label, r.x + r.w / 2, r.y + r.h / 2, &fonts::Font2, 1.0f, fg,
       textdatum_t::middle_center);
}

static void drawTopBar(const char* title, bool back) {
  tft.fillRect(0, 0, SCREEN_W, TOPBAR_H, Theme::PANEL_HI);
  tft.drawFastHLine(0, TOPBAR_H, SCREEN_W, Theme::LINE);
  if (back) {
    text("< Back", 8, TOPBAR_H / 2, &fonts::Font2, 1.0f, Theme::ACCENT,
         textdatum_t::middle_left);
    text(title, SCREEN_W / 2, TOPBAR_H / 2, &fonts::Font2, 1.0f, Theme::TXT,
         textdatum_t::middle_center);
  } else {
    text(title, 8, TOPBAR_H / 2, &fonts::Font2, 1.0f, Theme::TXT,
         textdatum_t::middle_left);
    // Wi-Fi AP badge (when the setup portal is running)
    if (webActive())
      text("AP", GEAR_X - 22, TOPBAR_H / 2, &fonts::Font0, 1.0f,
           Theme::ACCENT, textdatum_t::middle_right);
    // BLE status dot
    uint16_t dot = bleScanning() ? Theme::GREEN : Theme::RED;
    tft.fillCircle(GEAR_X - 14, TOPBAR_H / 2, 4, dot);
    // settings affordance (top-right touch target)
    text("SET", GEAR_X + 2, TOPBAR_H / 2, &fonts::Font2, 1.0f,
         Theme::TXT_DIM, textdatum_t::middle_left);
  }
}

// Pressure bar gauge: maps psi between (low-4) and (high+4) onto width w.
static void drawGauge(int x, int y, int w, int h, float psi, uint16_t col) {
  tft.fillRoundRect(x, y, w, h, 2, Theme::PANEL_HI);
  float lo = g_alarm.lowPsi - 4, hi = g_alarm.highPsi + 4;
  if (hi <= lo) hi = lo + 1;
  float f = (psi - lo) / (hi - lo);
  if (f < 0) f = 0; if (f > 1) f = 1;
  int fw = (int)(f * (w - 2));
  if (fw > 0) tft.fillRoundRect(x + 1, y + 1, fw, h - 2, 2, col);
}

// ===========================================================================
//  DASHBOARD
// ===========================================================================
struct TileCache { char psi[12]; char l2[20]; char age[10]; uint8_t status; bool valid; };
static TileCache s_cache[POS_COUNT];

static void drawTile(const Rect& r, uint8_t pos, const SensorConfig& sc,
                     const TyreReading& rd, uint32_t now, bool spare) {
  uint8_t st = deriveStatus(sc, rd, g_alarm, g_settings, now);
  uint16_t scol = statusColor(st);

  tft.fillRoundRect(r.x, r.y, r.w, r.h, 6, Theme::PANEL);
  tft.drawRoundRect(r.x, r.y, r.w, r.h, 6, Theme::LINE);
  // status accent stripe
  tft.fillRoundRect(r.x, r.y, 5, r.h, 6, scol);

  // position label
  text(posName(pos), r.x + 12, r.y + 4, &fonts::Font2, 1.0f, Theme::TXT_DIM,
       textdatum_t::top_left);

  // status shown by colour (left stripe). Additionally, when the tyre has gone
  // fully quiet, flag it with a red dot, top-right.
  if (st == ST_NO_SIGNAL) {
    tft.fillCircle(r.x + r.w - 13, r.y + 12, 6, Theme::RED);
    tft.drawCircle(r.x + r.w - 13, r.y + 12, 6, Theme::LINE);
  }

  char psiBuf[12]; char l2[24]; char ageBuf[12];
  if (st == ST_UNASSIGNED) {
    snprintf(psiBuf, sizeof(psiBuf), "--");
    snprintf(l2, sizeof(l2), "unassigned");
    snprintf(ageBuf, sizeof(ageBuf), "");
  } else if (st == ST_NO_SIGNAL) {
    snprintf(psiBuf, sizeof(psiBuf), "--");
    snprintf(l2, sizeof(l2), "%s  no signal", pUnit());
    if (rd.everSeen) snprintf(ageBuf, sizeof(ageBuf), "%lus", (now - rd.lastSeenMs) / 1000UL);
    else             snprintf(ageBuf, sizeof(ageBuf), "--");
  } else {
    fmtPressure(rd.pressurePsi, psiBuf, sizeof(psiBuf));
    char tb[12]; fmtTemp(rd.tempC, tb, sizeof(tb));
    snprintf(l2, sizeof(l2), "%s", tb);   // temperature only — no alternate unit
    snprintf(ageBuf, sizeof(ageBuf), "%lus ago", (now - rd.lastSeenMs) / 1000UL);
  }

  if (spare) {
    // wide short strip: label | value | gauge inline (handled by caller layout)
    text(psiBuf, r.x + 70, r.y + r.h / 2, &fonts::Font4, 1.0f, Theme::TXT,
         textdatum_t::middle_left);
    text(pUnit(), r.x + 132, r.y + r.h / 2, &fonts::Font0, 1.0f, Theme::TXT_DIM,
         textdatum_t::middle_left);
    if (st != ST_UNASSIGNED && st != ST_NO_SIGNAL)
      drawGauge(r.x + 168, r.y + 8, 80, 10, rd.pressurePsi, scol);  // stops before status chip
  } else {
    // big value (right-aligned) + unit to its right; sits below the chip row so
    // wide BAR values like "2.28" never collide with the status chip.
    text(psiBuf, r.x + 90, r.y + 36, &fonts::Font4, 1.0f,
         (st == ST_ALARM ? Theme::RED : Theme::TXT), textdatum_t::middle_right);
    text(pUnit(), r.x + 96, r.y + 40, &fonts::Font2, 1.0f, Theme::TXT_DIM,
         textdatum_t::middle_left);
    // gauge
    if (st != ST_UNASSIGNED && st != ST_NO_SIGNAL)
      drawGauge(r.x + 12, r.y + 55, r.w - 24, 6, rd.pressurePsi, scol);
    // second line: temperature
    text(l2, r.x + 12, r.y + 63, &fonts::Font0, 1.0f, Theme::TXT_DIM,
         textdatum_t::top_left);
    // age (bottom-right)
    text(ageBuf, r.x + r.w - 8, r.y + r.h - 9, &fonts::Font0, 1.0f,
         Theme::TXT_DIM, textdatum_t::middle_right);
    if (rd.muted)
      text("M", r.x + r.w - 8, r.y + 24, &fonts::Font0, 1.0f, Theme::AMBER,
           textdatum_t::top_right);
  }
}

static void dashFull() {
  tft.fillScreen(Theme::BG);
  drawTopBar("NX TPMS", false);
  for (int i = 0; i < POS_COUNT; ++i) s_cache[i].valid = false;
}

// returns true if a tile's displayed content changed
static bool tileChanged(uint8_t pos, const char* psi, const char* l2,
                        const char* age, uint8_t status) {
  TileCache& c = s_cache[pos];
  if (!c.valid || c.status != status ||
      strcmp(c.psi, psi) || strcmp(c.l2, l2) || strcmp(c.age, age)) {
    strncpy(c.psi, psi, sizeof(c.psi)); c.psi[sizeof(c.psi)-1]=0;
    strncpy(c.l2,  l2,  sizeof(c.l2));  c.l2[sizeof(c.l2)-1]=0;
    strncpy(c.age, age, sizeof(c.age)); c.age[sizeof(c.age)-1]=0;
    c.status = status; c.valid = true;
    return true;
  }
  return false;
}

static void dashLive() {
  uint32_t now = millis();

  // snapshot shared state under lock
  SensorConfig sc[POS_COUNT]; TyreReading rd[POS_COUNT];
  bleLock();
  memcpy(sc, g_sensors,  sizeof(sc));
  memcpy(rd, g_readings, sizeof(rd));
  bleUnlock();

  // alarm banner across the spare row position? Keep spare tile but overlay a
  // thin banner under the top bar when alarming.
  static bool s_lastBanner = false;
  bool banner = alarmActive();
  if (banner != s_lastBanner) {
    s_lastBanner = banner;
    drawTopBar("NX TPMS", false);     // clears any stale banner overlay
    for (int i = 0; i < POS_COUNT; i++) s_cache[i].valid = false;
  }

  // 2x2 grid
  for (int i = 0; i < 4; ++i) {
    uint8_t pos = TILE_POS[i];
    uint8_t st = deriveStatus(sc[pos], rd[pos], g_alarm, g_settings, now);
    char psi[12], l2[24], age[12];
    // recompute the same strings used for caching
    if (st == ST_UNASSIGNED) { snprintf(psi,sizeof(psi),"--"); snprintf(l2,sizeof(l2),"unassigned"); age[0]=0; }
    else if (st == ST_NO_SIGNAL) { snprintf(psi,sizeof(psi),"--"); snprintf(l2,sizeof(l2),"no signal"); snprintf(age,sizeof(age),"%lus", rd[pos].everSeen?(now-rd[pos].lastSeenMs)/1000UL:0); }
    else { fmtPressure(rd[pos].pressurePsi,psi,sizeof(psi)); char tb[12]; fmtTemp(rd[pos].tempC,tb,sizeof(tb)); snprintf(l2,sizeof(l2),"%s",tb); snprintf(age,sizeof(age),"%lus",(now-rd[pos].lastSeenMs)/1000UL); }
    if (tileChanged(pos, psi, l2, age, st))
      drawTile(TILE[i], pos, sc[pos], rd[pos], now, false);
  }

  // spare strip
  {
    uint8_t pos = SPARE;
    uint8_t st = deriveStatus(sc[pos], rd[pos], g_alarm, g_settings, now);
    char psi[12], l2[24], age[12];
    if (st == ST_UNASSIGNED) { snprintf(psi,sizeof(psi),"--"); l2[0]=0; age[0]=0; }
    else if (st == ST_NO_SIGNAL) { snprintf(psi,sizeof(psi),"--"); snprintf(l2,sizeof(l2),"no sig"); age[0]=0; }
    else { fmtPressure(rd[pos].pressurePsi,psi,sizeof(psi)); snprintf(l2,sizeof(l2)," "); snprintf(age,sizeof(age),"%lus",(now-rd[pos].lastSeenMs)/1000UL); }
    if (tileChanged(pos, psi, l2, age, st))
      drawTile(SPARE_TILE, pos, sc[pos], rd[pos], now, true);
  }

  // alarm banner / snooze hint overlaid on top bar area
  if (banner) {
    tft.fillRect(60, 4, GEAR_X - 70, 18, alarmSnoozed()? Theme::AMBER : Theme::RED);
    char b[28];
    if (alarmSnoozed()) {
      uint32_t rem = alarmSnoozeRemainingSec();
      snprintf(b, sizeof(b), "Snooze %lu:%02lu", (unsigned long)(rem / 60),
               (unsigned long)(rem % 60));
    } else {
      snprintf(b, sizeof(b), "! ALARM - tap to snooze");
    }
    text(b, 64, 13, &fonts::Font0, 1.0f, Theme::BG, textdatum_t::middle_left);
  }
}

// Tapping a tile (no pop-up page):
//   - if the tyre is alarming  -> snooze immediately, OR
//   - otherwise               -> toggle that tyre's mute.
// The dashboard just repaints (banner + "M" mute marker).
static void openOrSnooze(uint8_t pos) {
  bleLock();
  bool assigned = g_sensors[pos].mac[0] != '\0';
  bool alarming = assigned &&
      tyreAlarming(g_sensors[pos], g_readings[pos], g_alarm, g_settings, millis());
  if (alarming)        { /* snooze below */ }
  else if (assigned)   { g_readings[pos].muted = !g_readings[pos].muted; }
  bleUnlock();

  if (alarming) alarmSnooze();
  for (int i = 0; i < POS_COUNT; ++i) s_cache[i].valid = false;  // repaint tiles
  s_full = true;
}

static void dashTap(int x, int y) {
  if (y < TOPBAR_H) {
    if (x >= GEAR_X - 4) { s_screen = SCR_SETTINGS; s_full = true; }
    return;
  }
  for (int i = 0; i < 4; ++i)
    if (inRect(TILE[i], x, y)) { openOrSnooze(TILE_POS[i]); return; }
  if (inRect(SPARE_TILE, x, y)) { openOrSnooze(SPARE); }
}

// ===========================================================================
//  TYRE DETAIL
// ===========================================================================
static const Rect DT_MUTE   = { 12, 150, 296, 40 };
static const Rect DT_SNOOZE = { 12, 196, 296, 36 };

static void detailFull() {
  tft.fillScreen(Theme::BG);
  drawTopBar(posName(s_detailPos), true);

  uint32_t now = millis();
  SensorConfig sc; TyreReading rd;
  bleLock(); sc = g_sensors[s_detailPos]; rd = g_readings[s_detailPos]; bleUnlock();
  uint8_t st = deriveStatus(sc, rd, g_alarm, g_settings, now);

  // big readout
  char psi[12]; if (st==ST_UNASSIGNED||st==ST_NO_SIGNAL) snprintf(psi,sizeof(psi),"--"); else fmtPressure(rd.pressurePsi,psi,sizeof(psi));
  text(psi, 16, 64, &fonts::Font7, 1.2f, statusColor(st), textdatum_t::middle_left);
  text(pUnit(), 200, 50, &fonts::Font4, 1.0f, Theme::TXT_DIM, textdatum_t::middle_left);

  char tb[12]; fmtTemp(rd.tempC, tb, sizeof(tb));
  char line[40];
  if (st==ST_UNASSIGNED) snprintf(line,sizeof(line),"No sensor assigned");
  else if (st==ST_NO_SIGNAL) snprintf(line,sizeof(line),"No signal  (%s)", sc.mac);
  else snprintf(line,sizeof(line),"%s   %s   %lus ago   %s", tb, statusText(st), (now-rd.lastSeenMs)/1000UL, sc.mac);
  text(line, 16, 110, &fonts::Font2, 1.0f, Theme::TXT_DIM, textdatum_t::middle_left);

  if (st != ST_UNASSIGNED && st != ST_NO_SIGNAL)
    drawGauge(16, 128, 288, 12, rd.pressurePsi, statusColor(st));

  drawButton(DT_MUTE, rd.muted ? "Unmute" : "Mute", Theme::PANEL_HI, Theme::TXT);
  if (alarmActive())
    drawButton(DT_SNOOZE, alarmSnoozed() ? "Snoozed" : "Snooze alarm", Theme::AMBER, Theme::BG);
}

static void detailTap(int x, int y) {
  if (y < TOPBAR_H && x < 80) { s_screen = SCR_DASH; s_full = true; return; }
  if (inRect(DT_MUTE, x, y)) {
    bleLock(); g_readings[s_detailPos].muted = !g_readings[s_detailPos].muted; bleUnlock();
    s_full = true; return;
  }
  // (Unassign lives in Settings -> Sensors.)
  if (alarmActive() && inRect(DT_SNOOZE, x, y)) { alarmSnooze(); s_full = true; return; }
}

// ===========================================================================
//  SCAN / PAIR
// ===========================================================================
static const Rect SCAN_RESCAN = { 252, 2, 64, 22 };  // top-right, clear of title
static const int  SCAN_ROW_H  = 34;
static const int  SCAN_TOP    = TOPBAR_H + 6;
static DiscoveredSensor s_view[MAX_DISCOVERED];
static int s_viewN = 0;

static bool macAssigned(const char* mac) {
  for (int p = 0; p < POS_COUNT; ++p)
    if (g_sensors[p].mac[0] && macEqual(g_sensors[p].mac, mac)) return true;
  return false;
}

static void scanFull() {
  tft.fillScreen(Theme::BG);
  drawTopBar("Pair sensors", true);
  drawButton(SCAN_RESCAN, "Rescan", Theme::ACCENT, Theme::BG);
  s_lastDynamic = 0;  // force list refresh
}

static void scanLive() {
  if (millis() - s_lastDynamic < 800) return;
  s_lastDynamic = millis();

  DiscoveredSensor all[MAX_DISCOVERED];
  int n = bleGetDiscovered(all, 12000);
  // filter out already-assigned
  s_viewN = 0;
  bleLock();
  for (int i = 0; i < n; ++i)
    if (!macAssigned(all[i].mac) && s_viewN < MAX_DISCOVERED) s_view[s_viewN++] = all[i];
  bleUnlock();

  // clear list area
  tft.fillRect(0, SCAN_TOP, SCREEN_W, SCREEN_H - SCAN_TOP, Theme::BG);

  if (s_viewN == 0) {
    text("Scanning for sensors...", SCREEN_W/2, 110, &fonts::Font2, 1.0f, Theme::TXT_DIM, textdatum_t::middle_center);
    text("Deflate/inflate a tyre to wake its sensor.", SCREEN_W/2, 134, &fonts::Font0, 1.0f, Theme::GREY, textdatum_t::middle_center);
    return;
  }

  int maxRows = (SCREEN_H - SCAN_TOP) / SCAN_ROW_H;
  for (int i = 0; i < s_viewN && i < maxRows; ++i) {
    int ry = SCAN_TOP + i * SCAN_ROW_H;
    Rect r = { 6, ry, SCREEN_W - 12, SCAN_ROW_H - 4 };
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 5, Theme::PANEL);
    tft.drawRoundRect(r.x, r.y, r.w, r.h, 5, Theme::LINE);
    text(s_view[i].mac, r.x + 8, r.y + r.h/2, &fonts::Font2, 1.0f, Theme::TXT, textdatum_t::middle_left);
    char info[24];
    snprintf(info, sizeof(info), "%d %s  %ddBm", (int)lround(s_view[i].pressurePsi), "PSI", s_view[i].rssi);
    text(info, r.x + r.w - 8, r.y + r.h/2, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::middle_right);
  }
}

static void scanTap(int x, int y) {
  if (y < TOPBAR_H && x < 80) { s_screen = SCR_DASH; s_full = true; return; }
  if (inRect(SCAN_RESCAN, x, y)) { bleClearDiscovered(); s_viewN = 0; s_full = true; return; }
  int maxRows = (SCREEN_H - SCAN_TOP) / SCAN_ROW_H;
  for (int i = 0; i < s_viewN && i < maxRows; ++i) {
    int ry = SCAN_TOP + i * SCAN_ROW_H;
    Rect r = { 6, ry, SCREEN_W - 12, SCAN_ROW_H - 4 };
    if (inRect(r, x, y)) { strncpy(s_pickMac, s_view[i].mac, sizeof(s_pickMac)); s_pickMac[sizeof(s_pickMac)-1]=0; s_screen = SCR_PICK; s_full = true; return; }
  }
}

// ===========================================================================
//  POSITION PICKER
// ===========================================================================
static Rect pickRect(int i) {
  // 5 buttons: 2 cols x rows + spare full width
  if (i < 4) { int col=i%2, row=i/2; return { 10 + col*155, 60 + row*52, 145, 44 }; }
  return { 10, 164, 300, 44 };  // spare
}

static void pickFull() {
  tft.fillScreen(Theme::BG);
  drawTopBar("Assign position", true);
  char t[40]; snprintf(t, sizeof(t), "Sensor %s -> which tyre?", s_pickMac);
  text(t, SCREEN_W/2, 44, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::middle_center);
  for (int i = 0; i < POS_COUNT; ++i) {
    Rect r = pickRect(i);
    bool taken = g_sensors[i].mac[0] != '\0';
    drawButton(r, posName(i), taken ? Theme::PANEL : Theme::PANEL_HI, taken ? Theme::TXT_DIM : Theme::TXT);
  }
}

static void pickTap(int x, int y) {
  if (y < TOPBAR_H && x < 80) { s_screen = SCR_SCAN; s_full = true; return; }
  for (int i = 0; i < POS_COUNT; ++i) {
    if (inRect(pickRect(i), x, y)) {
      bleLock();
      strncpy(g_sensors[i].mac, s_pickMac, sizeof(g_sensors[i].mac));
      g_sensors[i].mac[sizeof(g_sensors[i].mac)-1] = '\0';
      g_sensors[i].enabled = true;
      g_readings[i] = TyreReading();
      bleUnlock();
      storageSaveSensors();
      bleRemoveDiscovered(g_sensors[i].mac);        // drop from scan list at once
      s_screen = SCR_SCAN; s_full = true; return;   // stay in pairing flow
    }
  }
}

// ===========================================================================
//  SETTINGS MENU
// ===========================================================================
static const char* MENU[] = { "Alarm Limits", "Units", "Brightness", "Signal Timing",
                              "Sensors", "Packet Format", "About / Reset" };
static const Screen MENU_SCR[] = { SCR_THRESH, SCR_UNITS, SCR_BRIGHT, SCR_TIMEOUTS,
                                   SCR_SENSORS, SCR_PACKET, SCR_ABOUT };
static const int MENU_N = 7;
static const int MENU_TOP = TOPBAR_H + 6, MENU_ROW_H = 29;

static void settingsFull() {
  tft.fillScreen(Theme::BG);
  drawTopBar("Settings", true);
  for (int i = 0; i < MENU_N; ++i) {
    int ry = MENU_TOP + i * MENU_ROW_H;
    Rect r = { 6, ry, SCREEN_W - 12, MENU_ROW_H - 4 };
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 5, Theme::PANEL);
    tft.drawRoundRect(r.x, r.y, r.w, r.h, 5, Theme::LINE);
    text(MENU[i], r.x + 12, r.y + r.h/2, &fonts::Font2, 1.0f, Theme::TXT, textdatum_t::middle_left);
    text(">", r.x + r.w - 12, r.y + r.h/2, &fonts::Font2, 1.0f, Theme::TXT_DIM, textdatum_t::middle_right);
  }
}
static void settingsTap(int x, int y) {
  if (y < TOPBAR_H && x < 80) { s_screen = SCR_DASH; s_full = true; return; }
  for (int i = 0; i < MENU_N; ++i) {
    int ry = MENU_TOP + i * MENU_ROW_H;
    Rect r = { 6, ry, SCREEN_W - 12, MENU_ROW_H - 4 };
    if (inRect(r, x, y)) { s_screen = MENU_SCR[i]; s_full = true; return; }
  }
}

// ---- generic stepper rows --------------------------------------------------
//  Y-anchored primitives (used directly by screens with custom row pitch)...
static Rect stepMinusY(int y){ return { 176, y, 44, 34 }; }
static Rect stepPlusY (int y){ return { 268, y, 44, 34 }; }
static void drawStepRowY(int y, const char* label, const char* value) {
  tft.fillRect(0, y, SCREEN_W, 38, Theme::BG);
  text(label, 12, y + 17, &fonts::Font2, 1.0f, Theme::TXT, textdatum_t::middle_left);
  drawButton(stepMinusY(y), "-", Theme::PANEL_HI, Theme::TXT);
  text(value, 244, y + 17, &fonts::Font2, 1.0f, Theme::ACCENT, textdatum_t::middle_center);
  drawButton(stepPlusY(y),  "+", Theme::PANEL_HI, Theme::TXT);
}
// ...and index-anchored wrappers (40px pitch) for Thresholds / Timeouts.
static int  stepY(int i){ return TOPBAR_H + 8 + i * 40; }
static Rect stepMinus(int i){ return stepMinusY(stepY(i)); }
static Rect stepPlus (int i){ return stepPlusY (stepY(i)); }
static void drawStepRow(int i, const char* label, const char* value) {
  drawStepRowY(stepY(i), label, value);
}

// ---- THRESHOLDS ------------------------------------------------------------
static const Rect TH_SAVE = { 12, 200, 296, 34 };
static void threshDraw() {
  char a[14],b[14],c[14],d[14];
  snprintf(a,sizeof(a),"%.0f PSI", g_alarm.lowPsi);
  snprintf(b,sizeof(b),"%.0f PSI", g_alarm.highPsi);
  snprintf(c,sizeof(c),"%d`C", g_alarm.highTempC);
  snprintf(d,sizeof(d),"%d min", g_alarm.snoozeMin);
  drawStepRow(0,"Low pressure", a);
  drawStepRow(1,"High pressure", b);
  drawStepRow(2,"High temp", c);
  drawStepRow(3,"Snooze", d);
}
static void threshFull(){ tft.fillScreen(Theme::BG); drawTopBar("Alarm Limits", true); threshDraw(); drawButton(TH_SAVE,"Save",Theme::GREEN,Theme::BG); }
static void threshTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  bool ch=false;
  if(inRect(stepMinus(0),x,y)){ g_alarm.lowPsi=max(0.0f,g_alarm.lowPsi-1); ch=true; }
  if(inRect(stepPlus (0),x,y)){ g_alarm.lowPsi=min(g_alarm.highPsi-1,g_alarm.lowPsi+1); ch=true; }
  if(inRect(stepMinus(1),x,y)){ g_alarm.highPsi=max(g_alarm.lowPsi+1,g_alarm.highPsi-1); ch=true; }
  if(inRect(stepPlus (1),x,y)){ g_alarm.highPsi=min(120.0f,g_alarm.highPsi+1); ch=true; }
  if(inRect(stepMinus(2),x,y)){ g_alarm.highTempC=max(0,g_alarm.highTempC-1); ch=true; }
  if(inRect(stepPlus (2),x,y)){ g_alarm.highTempC=min(150,g_alarm.highTempC+1); ch=true; }
  if(inRect(stepMinus(3),x,y)){ g_alarm.snoozeMin=max(1,g_alarm.snoozeMin-1); ch=true; }
  if(inRect(stepPlus (3),x,y)){ g_alarm.snoozeMin=min(60,g_alarm.snoozeMin+1); ch=true; }
  if(ch) threshDraw();
  if(inRect(TH_SAVE,x,y)){ storageSaveAlarm(); s_screen=SCR_SETTINGS; s_full=true; }
}

// ---- UNITS -----------------------------------------------------------------
static const Rect U_PRESS = { 12, 50, 296, 50 };
static const Rect U_TEMP  = { 12, 112, 296, 50 };
static const Rect U_SAVE  = { 12, 200, 296, 34 };
static void unitsDraw(){
  tft.fillRect(0,TOPBAR_H+1,SCREEN_W,SCREEN_H-TOPBAR_H-40,Theme::BG);
  text("Pressure", 16, U_PRESS.y-6, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::bottom_left);
  drawButton({U_PRESS.x,U_PRESS.y,144,U_PRESS.h}, "PSI", g_settings.unitBar?Theme::PANEL:Theme::ACCENT, g_settings.unitBar?Theme::TXT_DIM:Theme::BG);
  drawButton({U_PRESS.x+152,U_PRESS.y,144,U_PRESS.h}, "BAR", g_settings.unitBar?Theme::ACCENT:Theme::PANEL, g_settings.unitBar?Theme::BG:Theme::TXT_DIM);
  text("Temperature", 16, U_TEMP.y-6, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::bottom_left);
  drawButton({U_TEMP.x,U_TEMP.y,144,U_TEMP.h}, "C", g_settings.unitFahr?Theme::PANEL:Theme::ACCENT, g_settings.unitFahr?Theme::TXT_DIM:Theme::BG);
  drawButton({U_TEMP.x+152,U_TEMP.y,144,U_TEMP.h}, "F", g_settings.unitFahr?Theme::ACCENT:Theme::PANEL, g_settings.unitFahr?Theme::BG:Theme::TXT_DIM);
}
static void unitsFull(){ tft.fillScreen(Theme::BG); drawTopBar("Units", true); unitsDraw(); drawButton(U_SAVE,"Save",Theme::GREEN,Theme::BG); }
static void unitsTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  if(inRect({U_PRESS.x,U_PRESS.y,144,U_PRESS.h},x,y)){ g_settings.unitBar=false; unitsDraw(); }
  if(inRect({U_PRESS.x+152,U_PRESS.y,144,U_PRESS.h},x,y)){ g_settings.unitBar=true; unitsDraw(); }
  if(inRect({U_TEMP.x,U_TEMP.y,144,U_TEMP.h},x,y)){ g_settings.unitFahr=false; unitsDraw(); }
  if(inRect({U_TEMP.x+152,U_TEMP.y,144,U_TEMP.h},x,y)){ g_settings.unitFahr=true; unitsDraw(); }
  if(inRect(U_SAVE,x,y)){ storageSaveSettings(); s_screen=SCR_SETTINGS; s_full=true; }
}

// ---- BRIGHTNESS ------------------------------------------------------------
static const Rect B_MINUS = { 12, 60, 60, 44 };
static const Rect B_PLUS  = { 248, 60, 60, 44 };
static const Rect B_AUTO  = { 12, 120, 296, 44 };
static const Rect B_SAVE  = { 12, 200, 296, 34 };
static void brightDraw(){
  tft.fillRect(0,TOPBAR_H+1,SCREEN_W,SCREEN_H-TOPBAR_H-40,Theme::BG);
  drawButton(B_MINUS,"-",Theme::PANEL_HI,Theme::TXT);
  char v[16]; snprintf(v,sizeof(v),"%d", g_settings.brightness);
  text("Brightness", SCREEN_W/2, 50, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::middle_center);
  text(v, SCREEN_W/2, 82, &fonts::Font4, 1.0f, Theme::ACCENT, textdatum_t::middle_center);
  drawButton(B_PLUS,"+",Theme::PANEL_HI,Theme::TXT);
  drawButton(B_AUTO, g_settings.autoBrightness?"Auto (LDR): ON":"Auto (LDR): OFF",
             g_settings.autoBrightness?Theme::ACCENT:Theme::PANEL_HI,
             g_settings.autoBrightness?Theme::BG:Theme::TXT);
}
static void brightFull(){ tft.fillScreen(Theme::BG); drawTopBar("Brightness", true); brightDraw(); drawButton(B_SAVE,"Save",Theme::GREEN,Theme::BG); }
static void brightTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  bool ch=false;
  if(inRect(B_MINUS,x,y)){ int b=g_settings.brightness; b=max(10,b-15); g_settings.brightness=b; ch=true; }
  if(inRect(B_PLUS ,x,y)){ int b=g_settings.brightness; b=min(255,b+15); g_settings.brightness=b; ch=true; }
  if(inRect(B_AUTO ,x,y)){ g_settings.autoBrightness=!g_settings.autoBrightness; ch=true; }
  if(ch){ if(!g_settings.autoBrightness) displaySetBrightness(g_settings.brightness); brightDraw(); }
  if(inRect(B_SAVE,x,y)){ storageSaveSettings(); s_screen=SCR_SETTINGS; s_full=true; }
}

// ---- SIGNAL TIMING ---------------------------------------------------------
static const Rect TO_SAVE = { 12, 200, 296, 34 };
static void fmtDur(uint16_t s, char* buf, size_t n){
  if (s >= 60 && s % 60 == 0) snprintf(buf, n, "%u min", s / 60);
  else if (s >= 60)           snprintf(buf, n, "%um %us", s / 60, s % 60);
  else                        snprintf(buf, n, "%u s", s);
}
static void timeoutsDraw(){
  char a[16],b[16];
  fmtDur(g_settings.staleSec, a, sizeof(a));
  fmtDur(g_settings.deadSec,  b, sizeof(b));
  drawStepRow(0,"Old reading after", a);
  drawStepRow(1,"No signal after",   b);
}
static void timeoutsFull(){ tft.fillScreen(Theme::BG); drawTopBar("Signal Timing", true); timeoutsDraw(); drawButton(TO_SAVE,"Save",Theme::GREEN,Theme::BG); }
static void timeoutsTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  bool ch=false;
  if(inRect(stepMinus(0),x,y)){ if(g_settings.staleSec>15) g_settings.staleSec-=15; ch=true; }
  if(inRect(stepPlus (0),x,y)){ if(g_settings.staleSec+15<g_settings.deadSec) g_settings.staleSec+=15; ch=true; }
  if(inRect(stepMinus(1),x,y)){ if(g_settings.deadSec>g_settings.staleSec+30) g_settings.deadSec-=30; ch=true; }
  if(inRect(stepPlus (1),x,y)){ if(g_settings.deadSec<1800) g_settings.deadSec+=30; ch=true; }
  if(ch) timeoutsDraw();
  if(inRect(TO_SAVE,x,y)){ storageSaveSettings(); s_screen=SCR_SETTINGS; s_full=true; }
}

// ---- SENSORS / PAIRING -----------------------------------------------------
static const Rect SN_ADD    = {   6, 200, 180, 34 };
static const Rect SN_SWAP   = { 194, 200, 120, 34 };
static const Rect SN_CANCEL = {   6, 200, 308, 34 };   // shown in swap mode
static bool s_swapMode  = false;
static int  s_swapFirst = -1;                          // first position picked

static Rect snRow(int i){ int ry=TOPBAR_H+6+i*32; return { 6, ry, SCREEN_W-12, 28 }; }
static Rect snUnassign(int i){ Rect r=snRow(i); return { r.x+r.w-78, r.y+2, 72, 24 }; }

// Exchange the sensor mapping (and live readings) between two positions.
static void swapPositions(int a, int b) {
  bleLock();
  SensorConfig sc = g_sensors[a]; g_sensors[a] = g_sensors[b]; g_sensors[b] = sc;
  TyreReading  rd = g_readings[a]; g_readings[a] = g_readings[b]; g_readings[b] = rd;
  bleUnlock();
  storageSaveSensors();
}

static void sensorsFull(){
  tft.fillScreen(Theme::BG);
  const char* title = !s_swapMode ? "Sensors"
                    : (s_swapFirst < 0 ? "Swap: pick 1st tyre" : "Swap: pick 2nd tyre");
  drawTopBar(title, true);

  for(int i=0;i<POS_COUNT;i++){
    Rect r=snRow(i);
    bool sel = (s_swapMode && i==s_swapFirst);
    tft.fillRoundRect(r.x,r.y,r.w,r.h,5, sel ? Theme::PANEL_HI : Theme::PANEL);
    if(sel) tft.drawRoundRect(r.x,r.y,r.w,r.h,5,Theme::ACCENT);
    char l[40];
    if(g_sensors[i].mac[0]) snprintf(l,sizeof(l),"%s  %s", posShort(i), g_sensors[i].mac);
    else snprintf(l,sizeof(l),"%s  (unassigned)", posShort(i));
    text(l, r.x+8, r.y+r.h/2, &fonts::Font2, 1.0f,
         sel?Theme::ACCENT:Theme::TXT, textdatum_t::middle_left);
    if(!s_swapMode && g_sensors[i].mac[0]) drawButton(snUnassign(i),"Remove",Theme::PANEL_HI,Theme::RED);
  }

  if(s_swapMode){
    drawButton(SN_CANCEL,"Cancel swap",Theme::PANEL_HI,Theme::TXT);
  } else {
    drawButton(SN_ADD,"+ Pair sensor",Theme::ACCENT,Theme::BG);
    drawButton(SN_SWAP,"Swap tyres",Theme::PANEL_HI,Theme::TXT);
  }
}

static void sensorsTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_swapMode=false; s_swapFirst=-1; s_screen=SCR_SETTINGS; s_full=true; return; }

  if(s_swapMode){
    if(inRect(SN_CANCEL,x,y)){ s_swapMode=false; s_swapFirst=-1; s_full=true; return; }
    for(int i=0;i<POS_COUNT;i++){
      if(inRect(snRow(i),x,y)){
        if(s_swapFirst<0){ s_swapFirst=i; }                 // pick first
        else if(i==s_swapFirst){ s_swapFirst=-1; }          // tap again = deselect
        else { swapPositions(s_swapFirst,i); s_swapMode=false; s_swapFirst=-1; } // do it
        s_full=true; return;
      }
    }
    return;
  }

  for(int i=0;i<POS_COUNT;i++){
    if(g_sensors[i].mac[0] && inRect(snUnassign(i),x,y)){
      bleLock(); g_sensors[i].mac[0]='\0'; g_readings[i]=TyreReading(); bleUnlock();
      storageSaveSensors(); s_full=true; return;
    }
  }
  if(inRect(SN_ADD,x,y)){ bleClearDiscovered(); s_screen=SCR_SCAN; s_full=true; return; }
  if(inRect(SN_SWAP,x,y)){ s_swapMode=true; s_swapFirst=-1; s_full=true; }
}

// ---- PACKET FORMAT ---------------------------------------------------------
//  Live editor for the sensor packet layout (length / indices / temp offset /
//  pressure scale). Lets a new sensor batch be re-mapped without a reflash.
//  g_fmt is read by the BLE callback, so mutate it under bleLock().
static int pkY(int i){ return TOPBAR_H + 6 + i * 34; }
static const Rect PK_SAVE = { 12, 204, 296, 32 };
static void packetDraw(){
  char a[14],b[14],c[14],d[14],e[14];
  snprintf(a,sizeof(a),"%u B", g_fmt.length);
  snprintf(b,sizeof(b),"%u", g_fmt.pIdx);
  snprintf(c,sizeof(c),"%u", g_fmt.tIdx);
  snprintf(d,sizeof(d),"-%d", g_fmt.tempOffset);
  snprintf(e,sizeof(e),"x%.2f", g_fmt.pScale);
  drawStepRowY(pkY(0),"Length",         a);
  drawStepRowY(pkY(1),"Pressure idx",   b);
  drawStepRowY(pkY(2),"Temp idx",       c);
  drawStepRowY(pkY(3),"Temp offset",    d);
  drawStepRowY(pkY(4),"Pressure scale", e);
}
static void packetFull(){
  tft.fillScreen(Theme::BG); drawTopBar("Packet Format", true);
  packetDraw();
  drawButton(PK_SAVE,"Save",Theme::GREEN,Theme::BG);
}
static void packetTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  bool ch=false;
  bleLock();
  if(inRect(stepMinusY(pkY(0)),x,y)){ if(g_fmt.length>8)  g_fmt.length--; ch=true; }
  if(inRect(stepPlusY (pkY(0)),x,y)){ if(g_fmt.length<31) g_fmt.length++; ch=true; }
  if(inRect(stepMinusY(pkY(1)),x,y)){ if(g_fmt.pIdx>0) g_fmt.pIdx--; ch=true; }
  if(inRect(stepPlusY (pkY(1)),x,y)){ if(g_fmt.pIdx<g_fmt.length-1) g_fmt.pIdx++; ch=true; }
  if(inRect(stepMinusY(pkY(2)),x,y)){ if(g_fmt.tIdx>0) g_fmt.tIdx--; ch=true; }
  if(inRect(stepPlusY (pkY(2)),x,y)){ if(g_fmt.tIdx<g_fmt.length-1) g_fmt.tIdx++; ch=true; }
  if(inRect(stepMinusY(pkY(3)),x,y)){ if(g_fmt.tempOffset>0)   g_fmt.tempOffset--; ch=true; }
  if(inRect(stepPlusY (pkY(3)),x,y)){ if(g_fmt.tempOffset<200) g_fmt.tempOffset++; ch=true; }
  if(inRect(stepMinusY(pkY(4)),x,y)){ if(g_fmt.pScale>0.50f) g_fmt.pScale-=0.05f; ch=true; }
  if(inRect(stepPlusY (pkY(4)),x,y)){ if(g_fmt.pScale<2.00f) g_fmt.pScale+=0.05f; ch=true; }
  if(g_fmt.pIdx>=g_fmt.length) g_fmt.pIdx=g_fmt.length-1;   // keep indices valid
  if(g_fmt.tIdx>=g_fmt.length) g_fmt.tIdx=g_fmt.length-1;
  bleUnlock();
  if(ch) packetDraw();
  if(inRect(PK_SAVE,x,y)){ storageSavePacket(); s_screen=SCR_SETTINGS; s_full=true; }
}

// ---- ABOUT / RESET ---------------------------------------------------------
static const Rect AB_RESET = { 12, 120, 296, 38 };
static const Rect AB_CAL   = { 12, 166, 296, 38 };
static void aboutFull(){
  tft.fillScreen(Theme::BG); drawTopBar("About", true);
  text("NX TPMS - CYD receiver", 16, 40, &fonts::Font2, 1.0f, Theme::TXT, textdatum_t::top_left);
  char pk[32]; snprintf(pk,sizeof(pk),"TPMS packets: %lu",(unsigned long)bleTpmsPacketCount());
  text(pk, 16, 64, &fonts::Font0, 1.0f, Theme::TXT_DIM, textdatum_t::top_left);
  text("Open-source. Brand names are the", 16, 82, &fonts::Font0, 1.0f, Theme::GREY, textdatum_t::top_left);
  text("property of their respective owners.", 16, 96, &fonts::Font0, 1.0f, Theme::GREY, textdatum_t::top_left);
  drawButton(AB_RESET,"Factory reset pairings",Theme::PANEL_HI,Theme::RED);
  drawButton(AB_CAL,"Recalibrate touch",Theme::PANEL_HI,Theme::TXT);
}
static void aboutTap(int x,int y){
  if (y<TOPBAR_H && x<80){ s_screen=SCR_SETTINGS; s_full=true; return; }
  if(inRect(AB_RESET,x,y)){ bleLock(); storageFactoryReset(); for(int i=0;i<POS_COUNT;i++) g_readings[i]=TyreReading(); bleUnlock(); s_full=true; }
  if(inRect(AB_CAL,x,y)){ displayCalibrateTouch(); s_full=true; }
}

// ===========================================================================
//  Dispatch
// ===========================================================================
static void drawFull() {
  switch (s_screen) {
    case SCR_DASH:     dashFull();     break;
    case SCR_DETAIL:   detailFull();   break;
    case SCR_SCAN:     scanFull();     break;
    case SCR_PICK:     pickFull();     break;
    case SCR_SETTINGS: settingsFull(); break;
    case SCR_THRESH:   threshFull();   break;
    case SCR_UNITS:    unitsFull();    break;
    case SCR_BRIGHT:   brightFull();   break;
    case SCR_TIMEOUTS: timeoutsFull(); break;
    case SCR_SENSORS:  sensorsFull();  break;
    case SCR_PACKET:   packetFull();   break;
    case SCR_ABOUT:    aboutFull();    break;
  }
}
static void drawLive() {
  switch (s_screen) {
    case SCR_DASH: dashLive(); break;
    case SCR_SCAN: scanLive(); break;
    default: break;   // static screens
  }
}
static void dispatchTap(int x, int y) {
  switch (s_screen) {
    case SCR_DASH:     dashTap(x,y);     break;
    case SCR_DETAIL:   detailTap(x,y);   break;
    case SCR_SCAN:     scanTap(x,y);     break;
    case SCR_PICK:     pickTap(x,y);     break;
    case SCR_SETTINGS: settingsTap(x,y); break;
    case SCR_THRESH:   threshTap(x,y);   break;
    case SCR_UNITS:    unitsTap(x,y);    break;
    case SCR_BRIGHT:   brightTap(x,y);   break;
    case SCR_TIMEOUTS: timeoutsTap(x,y); break;
    case SCR_SENSORS:  sensorsTap(x,y);  break;
    case SCR_PACKET:   packetTap(x,y);   break;
    case SCR_ABOUT:    aboutTap(x,y);    break;
  }
}

// ---------------------------------------------------------------------------
//  Touch edge detection
// ---------------------------------------------------------------------------
static bool     s_wasDown = false;
static uint32_t s_lastTap = 0;

static void pollTouch() {
  int32_t x, y;
  bool down = tft.getTouch(&x, &y);
  if (down && !s_wasDown && (millis() - s_lastTap) > 140) {
    s_lastTap = millis();
    dispatchTap((int)x, (int)y);
  }
  s_wasDown = down;
}

// ---------------------------------------------------------------------------
//  Public
// ---------------------------------------------------------------------------
void uiBegin() {
  s_screen = SCR_DASH;
  drawFull();
  s_full = false;
}

void uiTick() {
  pollTouch();
  if (s_full) { s_full = false; drawFull(); }
  // throttle live refresh to ~5 fps
  if (millis() - s_lastDynamic >= 200 || s_screen == SCR_SCAN) {
    if (s_screen != SCR_SCAN) s_lastDynamic = millis();
    drawLive();
  }
}
