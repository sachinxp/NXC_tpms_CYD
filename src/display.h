// =============================================================================
//  display.h — Global display object, theme palette, brightness, status colours.
// =============================================================================
#pragma once
#include "display_cyd.h"
#include "types.h"

extern LGFX_CYD tft;

// constexpr RGB565 packer
constexpr uint16_t RGB565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// ---- Theme (dark dashboard, single amber/green/red accent set) --------------
namespace Theme {
  constexpr uint16_t BG       = RGB565(  8,  10,  14);  // near-black
  constexpr uint16_t PANEL    = RGB565( 22,  26,  34);  // tile background
  constexpr uint16_t PANEL_HI = RGB565( 34,  40,  52);  // tile pressed / header
  constexpr uint16_t LINE     = RGB565( 48,  54,  66);  // hairlines
  constexpr uint16_t TXT      = RGB565(232, 236, 242);  // primary text
  constexpr uint16_t TXT_DIM  = RGB565(140, 148, 162);  // secondary text
  constexpr uint16_t ACCENT   = RGB565( 64, 160, 255);  // blue accent
  constexpr uint16_t GREEN    = RGB565( 60, 200, 120);
  constexpr uint16_t AMBER    = RGB565(245, 178,  60);
  constexpr uint16_t YELLOW   = RGB565(255, 224,  32);  // "old reading" state
  constexpr uint16_t RED      = RGB565(240,  72,  72);
  constexpr uint16_t GREY     = RGB565( 96, 102, 116);
}

void    displayBegin();                 // init panel, rotation, brightness, touch cal
void    displaySetBrightness(uint8_t v);
uint16_t statusColor(uint8_t status);   // TyreStatus -> theme colour
const char* statusText(uint8_t status);

// Run the interactive touch calibration and persist it (first boot / on demand).
void displayCalibrateTouch();
