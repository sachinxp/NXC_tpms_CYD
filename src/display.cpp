// =============================================================================
//  display.cpp
// =============================================================================
#include "display.h"
#include "storage.h"

LGFX_CYD tft;

void displaySetBrightness(uint8_t v) {
  tft.setBrightness(v);
}

uint16_t statusColor(uint8_t status) {
  switch (status) {
    case ST_NORMAL:    return Theme::GREEN;
    case ST_STALE:     return Theme::YELLOW;
    case ST_ALARM:     return Theme::RED;
    case ST_NO_SIGNAL: return Theme::RED;
    case ST_UNASSIGNED:
    default:           return Theme::GREY;
  }
}

const char* statusText(uint8_t status) {
  switch (status) {
    case ST_NORMAL:    return "OK";
    case ST_STALE:     return "Old reading";
    case ST_ALARM:     return "Alarm";
    case ST_NO_SIGNAL: return "No signal";
    case ST_UNASSIGNED:return "Not set";
    default:           return "?";
  }
}

void displayCalibrateTouch() {
  uint16_t cal[8];
  tft.fillScreen(Theme::BG);
  tft.setTextColor(Theme::TXT, Theme::BG);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextSize(1);
  tft.drawString("Touch the corners as they light up", SCREEN_W / 2, SCREEN_H / 2 - 16);
  tft.drawString("(touch calibration)",                SCREEN_W / 2, SCREEN_H / 2 + 4);
  delay(600);
  // LovyanGFX walks the 4 corners; fills cal[] with the result.
  tft.calibrateTouch(cal, Theme::ACCENT, Theme::BG, 18);
  storageSaveTouchCal(cal);
}

void displayBegin() {
  tft.init();
  tft.setRotation(SCREEN_ROTATION);
  tft.setBrightness(g_settings.brightness);
  tft.fillScreen(Theme::BG);

  // No startup calibration prompt. Apply a saved calibration if one exists;
  // otherwise use the panel's default touch mapping (from display_cyd.h).
  // Calibrate on demand from Settings -> About -> Recalibrate touch.
  uint16_t cal[8];
  if (storageLoadTouchCal(cal)) {
    tft.setTouchCalibrate(cal);
  }
}
