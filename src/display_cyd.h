// =============================================================================
//  display_cyd.h — LovyanGFX board profile for the ESP32-2432S028R (CYD).
//
//  ILI9341 panel on SPI2 (HSPI), XPT2046 touch on SPI3 (VSPI) — the two
//  controllers are on SEPARATE buses on this board, so they are configured with
//  independent spi_host values. Backlight on GPIO 21 (active-high) is driven by
//  LovyanGFX's Light_PWM (LEDC channel 7).
// =============================================================================
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "config.h"

class LGFX_CYD : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Bus_SPI       _bus;
  lgfx::Light_PWM     _light;
  lgfx::Touch_XPT2046 _touch;

 public:
  LGFX_CYD() {
    // ---- Display SPI bus (SPI2_HOST / "HSPI") --------------------------------
    {
      auto cfg = _bus.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = 40000000;
      cfg.freq_read   = 16000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = PIN_TFT_SCLK;
      cfg.pin_mosi    = PIN_TFT_MOSI;
      cfg.pin_miso    = PIN_TFT_MISO;
      cfg.pin_dc      = PIN_TFT_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    // ---- Panel --------------------------------------------------------------
    {
      auto cfg = _panel.config();
      cfg.pin_cs           = PIN_TFT_CS;
      cfg.pin_rst          = PIN_TFT_RST;     // -1, tied to board reset
      cfg.pin_busy         = -1;
      cfg.panel_width      = 240;
      cfg.panel_height     = 320;
      cfg.offset_x         = 0;
      cfg.offset_y         = 0;
      cfg.offset_rotation  = 0;
      cfg.dummy_read_pixel = 8;
      cfg.dummy_read_bits  = 1;
      cfg.readable         = true;
      cfg.invert           = false;
      cfg.rgb_order        = false;
      cfg.dlen_16bit       = false;
      cfg.bus_shared       = false;           // display bus not shared with SD
      _panel.config(cfg);
    }
    // ---- Backlight (PWM, active-high) ---------------------------------------
    {
      auto cfg = _light.config();
      cfg.pin_bl      = PIN_TFT_BL;
      cfg.invert      = false;
      cfg.freq        = 12000;
      cfg.pwm_channel = 7;                     // keep clear of buzzer ch 0
      _light.config(cfg);
      _panel.setLight(&_light);
    }
    // ---- Touch (XPT2046 on SPI3_HOST / "VSPI") ------------------------------
    {
      auto cfg = _touch.config();
      cfg.x_min          = 300;
      cfg.x_max          = 3900;
      cfg.y_min          = 200;
      cfg.y_max          = 3700;
      cfg.pin_int        = PIN_TOUCH_IRQ;
      cfg.bus_shared     = false;
      cfg.offset_rotation= 0;
      cfg.spi_host       = SPI3_HOST;
      cfg.freq           = 1000000;
      cfg.pin_sclk       = PIN_TOUCH_SCLK;
      cfg.pin_mosi       = PIN_TOUCH_MOSI;
      cfg.pin_miso       = PIN_TOUCH_MISO;
      cfg.pin_cs         = PIN_TOUCH_CS;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }

    setPanel(&_panel);
  }
};
