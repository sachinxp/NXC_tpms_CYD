// =============================================================================
//  hardware.cpp
// =============================================================================
#include "hardware.h"
#include "config.h"
#include <Arduino.h>

// ---- LEDC API differs between Arduino-ESP32 2.x and 3.x ----------------------
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  #define LEDC_TONE_BEGIN(pin,ch)   ledcAttach((pin), 2000, 10)
  #define LEDC_TONE(pin,ch,freq)    ledcWriteTone((pin), (freq))
  #define LEDC_TONE_STOP(pin,ch)    ledcWriteTone((pin), 0)
#else
  #define LEDC_TONE_BEGIN(pin,ch)   do { ledcSetup((ch), 2000, 10); ledcAttachPin((pin), (ch)); } while (0)
  #define LEDC_TONE(pin,ch,freq)    ledcWriteTone((ch), (freq))
  #define LEDC_TONE_STOP(pin,ch)    ledcWriteTone((ch), 0)
#endif

static bool   s_buzzerInit = false;

void hwBegin() {
  // RGB LED — active LOW. Drive HIGH (off) at boot.
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  ledOff();

  // Buzzer LEDC tone channel.
  LEDC_TONE_BEGIN(PIN_BUZZER, BUZZER_LEDC_CHANNEL);
  LEDC_TONE_STOP(PIN_BUZZER, BUZZER_LEDC_CHANNEL);
  s_buzzerInit = true;

  // LDR ADC.
  analogReadResolution(12);                 // 0..4095
  analogSetPinAttenuation(PIN_LDR, ADC_11db);
}

void ledSet(bool r, bool g, bool b) {
  // active LOW: lit => drive pin LOW
  digitalWrite(PIN_LED_R, r ? LOW : HIGH);
  digitalWrite(PIN_LED_G, g ? LOW : HIGH);
  digitalWrite(PIN_LED_B, b ? LOW : HIGH);
}
void ledOff() { ledSet(false, false, false); }

void buzzerTone(uint32_t freqHz) {
  if (!s_buzzerInit) return;
  LEDC_TONE(PIN_BUZZER, BUZZER_LEDC_CHANNEL, freqHz);
}
void buzzerOff() {
  if (!s_buzzerInit) return;
  LEDC_TONE_STOP(PIN_BUZZER, BUZZER_LEDC_CHANNEL);
}

void buzzerStartupTone() {
  // short ascending chime: G6 -> C7 -> E7
  static const uint16_t notes[3] = { 1568, 2093, 2637 };
  for (int i = 0; i < 3; ++i) { buzzerTone(notes[i]); delay(120); }
  buzzerOff();
}

// --- LDR smoothing -----------------------------------------------------------
static float s_ldrEma = -1.0f;            // exponential moving average

int ldrRawSmoothed() {
  int raw = analogRead(PIN_LDR);
  if (s_ldrEma < 0) s_ldrEma = raw;
  s_ldrEma += (raw - s_ldrEma) * 0.10f;   // ~10% per call
  return (int)s_ldrEma;
}

uint8_t ldrToBrightness() {
  int v = ldrRawSmoothed();               // 0 (dark) .. 4095 (bright)
  // The CYD LDR pulls toward Vcc in the dark on many revisions; map generically
  // and clamp so the screen is never fully off.
  long b = map(v, 100, 3000, 30, 255);
  if (b < 20)  b = 20;
  if (b > 255) b = 255;
  return (uint8_t)b;
}
