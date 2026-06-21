// =============================================================================
//  hardware.h — Low-level I/O: RGB LED, buzzer (LEDC tone), LDR (ambient light).
//
//  Backlight PWM is owned by LovyanGFX (see display_cyd.h / displaySetBrightness)
//  because it must be configured together with the panel; everything else lives
//  here.
// =============================================================================
#pragma once
#include <stdint.h>

void hwBegin();

// --- RGB LED (common-anode, active-LOW). Values are logical (true = lit). ----
void ledSet(bool r, bool g, bool b);
void ledOff();

// --- Buzzer (GPIO 26 via transistor), LEDC square-wave tone. -----------------
void buzzerTone(uint32_t freqHz);   // start a continuous tone
void buzzerOff();
void buzzerStartupTone();           // short ascending jingle (blocks ~360 ms)

// --- LDR / photoresistor on input-only ADC pin. ------------------------------
//  Returns a smoothed 0..4095 raw reading.
int  ldrRawSmoothed();
//  Map the smoothed LDR reading to a 0..255 backlight value (bright room ->
//  bright screen). Clamped to a comfortable minimum so it never goes black.
uint8_t ldrToBrightness();
