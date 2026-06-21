// =============================================================================
//  config.h — Board pinout, packet format and tunable constants.
//  ESP32-2432S028R "Cheap Yellow Display" (CYD).
//
//  Everything that depends on the *physical board* or the *sensor batch* lives
//  here so a different revision / sensor profile can be re-mapped without
//  touching logic code.
// =============================================================================
#pragma once
#include <stdint.h>

// ---------------------------------------------------------------------------
//  Display (ILI9341, SPI bus #2 / "HSPI" on the CYD)
// ---------------------------------------------------------------------------
#define PIN_TFT_MISO   12
#define PIN_TFT_MOSI   13
#define PIN_TFT_SCLK   14
#define PIN_TFT_CS     15
#define PIN_TFT_DC      2
#define PIN_TFT_RST    -1     // tied to board reset
#define PIN_TFT_BL     21     // backlight, ACTIVE-HIGH, PWM-dimmable

// ---------------------------------------------------------------------------
//  Touch (XPT2046, separate SPI bus #3 / "VSPI")
// ---------------------------------------------------------------------------
#define PIN_TOUCH_SCLK 25
#define PIN_TOUCH_CS   33
#define PIN_TOUCH_MOSI 32
#define PIN_TOUCH_MISO 39     // input-only
#define PIN_TOUCH_IRQ  36     // input-only

// ---------------------------------------------------------------------------
//  Other peripherals
// ---------------------------------------------------------------------------
#define PIN_LED_R       4     // RGB LED, common anode -> ACTIVE-LOW
#define PIN_LED_G      16
#define PIN_LED_B      17
#define PIN_LDR        34     // input-only ADC, ambient light
#define PIN_BUZZER     26     // DAC1-capable; driven via on-board transistor

// BOOT button (GPIO0, active-LOW). Held/ pressed during runtime to toggle the
// Wi-Fi setup portal (useful when a board's resistive touch isn't working).
#define PIN_BOOT        0

// SD card (VSPI) — wired but optional; not used by default.
#define PIN_SD_CS       5
#define PIN_SD_MOSI    23
#define PIN_SD_MISO    19
#define PIN_SD_SCK     18

// ---------------------------------------------------------------------------
//  Backlight / buzzer LEDC channels (avoid clashing with each other).
//  LovyanGFX drives the backlight on its own channel (7, see display_cyd.h).
// ---------------------------------------------------------------------------
#define BUZZER_LEDC_CHANNEL   0
#define BUZZER_TONE_HZ     2700      // resonant-ish frequency for a small buzzer

// ---------------------------------------------------------------------------
//  Display geometry (landscape)
// ---------------------------------------------------------------------------
#define SCREEN_W      320
#define SCREEN_H      240
#define SCREEN_ROTATION 1           // landscape, USB on the right

// ---------------------------------------------------------------------------
//  BLE TPMS packet format  (ESP32 / NimBLE convention — see README §protocol)
//
//  Manufacturer data as returned by NimBLE getManufacturerData() *includes* the
//  2-byte company ID, so the array is 25 bytes:
//
//   idx: 0  1 | 2  | 3  | 4 ............ 19 | 20 21 | 22 | 23 | 24
//        4C 00  02   15   FF..............E0   5D 1D   1F   PP   TT
//        ^Apple ^typ ^len ^16-byte UUID       ^Major  ^Mhi ^PSI ^Temp
//
//   pressurePsi = data[length-2]            (index 23)
//   tempC       = data[length-1] - 110      (index 24)
//
//  On *Android* the company ID is stripped, giving 23 bytes (PSI@21, temp@22).
//  This firmware uses the 25-byte / ESP32 convention. Keep these as named,
//  editable constants so a new sensor batch can be re-mapped without a reflash.
// ---------------------------------------------------------------------------
struct PacketFormat {
  uint8_t length     = 25;   // expected manufacturer-data length (incl. company ID)
  uint8_t pIdx       = 23;   // pressure byte index            (== length - 2)
  uint8_t tIdx       = 24;   // temperature byte index         (== length - 1)
  int     tempOffset = 110;  // tempC = raw - tempOffset
  float   pScale     = 1.0f; // pressurePsi = raw * pScale
};

// Apple company ID little-endian (0x004C) at bytes [0..1] of NimBLE mfg data.
static const uint8_t  TPMS_COMPANY_ID_LO = 0x4C;
static const uint8_t  TPMS_COMPANY_ID_HI = 0x00;
// iBeacon prefix bytes [2..3] = type(0x02) + length(0x15).
static const uint8_t  TPMS_IBEACON_TYPE  = 0x02;
static const uint8_t  TPMS_IBEACON_LEN   = 0x15;

// Optional stricter match: the proximity UUID (bytes 4..19) of these sensors is
// a fixed marker that begins with 0xFF. Set REQUIRE_UUID_MARKER to also gate on
// it; by default we accept on (company-id + length) OR (MAC already assigned).
#define TPMS_UUID_MARKER_BYTE0   0xFF
#define REQUIRE_UUID_MARKER      0

// ---------------------------------------------------------------------------
//  Unit conversions
// ---------------------------------------------------------------------------
static inline float psiToBar(float psi)  { return psi * 0.0689476f; }
static inline float cToF(float c)         { return c * 9.0f / 5.0f + 32.0f; }
