// =============================================================================
//  alarm.cpp
// =============================================================================
#include "alarm.h"
#include "config.h"
#include "logic.h"
#include "storage.h"
#include "ble_tpms.h"
#include "hardware.h"
#include <Arduino.h>

static uint32_t s_snoozeUntil = 0;     // millis(); 0 = not snoozed
static bool     s_anyAlarm    = false; // last computed alarm condition
static bool     s_buzzerOn    = false;
static uint8_t  s_lastStatus[POS_COUNT] = {0}; // for edge detection
static uint32_t s_chirpUntil  = 0;     // one-shot "old reading" beep window

void alarmBegin() {
  s_snoozeUntil = 0;
  s_anyAlarm = false;
  s_buzzerOn = false;
  s_chirpUntil = 0;
  for (int p = 0; p < POS_COUNT; ++p) s_lastStatus[p] = ST_UNASSIGNED;
  buzzerOff();
  ledOff();
}

bool alarmActive() { return s_anyAlarm; }

bool alarmSnoozed() {
  return s_snoozeUntil != 0 && (int32_t)(s_snoozeUntil - millis()) > 0;
}

uint32_t alarmSnoozeRemainingSec() {
  if (!alarmSnoozed()) return 0;
  return (s_snoozeUntil - millis() + 999) / 1000;
}

void alarmSnooze() {
  s_snoozeUntil = millis() + (uint32_t)g_alarm.snoozeMin * 60UL * 1000UL;
}

bool alarmTick() {
  uint32_t now = millis();

  // Evaluate all tyres under lock: continuous-alarm condition + detect the
  // moment a tyre newly becomes "old reading" (stale) for a one-shot chirp.
  bool anyAlarm = false;
  bool newStale = false;
  bleLock();
  for (int p = 0; p < POS_COUNT; ++p) {
    uint8_t st = deriveStatus(g_sensors[p], g_readings[p], g_alarm, g_settings, now);
    bool active = g_sensors[p].mac[0] && g_sensors[p].enabled && !g_readings[p].muted;

    if (active && tyreAlarming(g_sensors[p], g_readings[p], g_alarm, g_settings, now))
      anyAlarm = true;

    // edge: anything -> STALE on an active tyre fires a single alert.
    if (active && st == ST_STALE && s_lastStatus[p] != ST_STALE)
      newStale = true;

    s_lastStatus[p] = st;
  }
  bleUnlock();
  s_anyAlarm = anyAlarm;

  // Schedule the one-time "old reading" chirp (skip if a full alarm is already
  // sounding — the louder alarm takes precedence).
  if (newStale && !anyAlarm) s_chirpUntil = now + 180;   // ~180 ms single beep

  // Auto-clear an expired snooze.
  if (s_snoozeUntil && (int32_t)(s_snoozeUntil - now) <= 0) s_snoozeUntil = 0;
  // If the fault cleared entirely, drop any snooze so it re-arms cleanly.
  if (!anyAlarm) s_snoozeUntil = 0;

  bool continuous = anyAlarm && !alarmSnoozed();
  bool chirping   = (int32_t)(s_chirpUntil - now) > 0;

  if (continuous) {
    // Pulse buzzer + blink red LED (~1 Hz, 25% duty).
    bool phaseOn = (now % 1000) < 250;
    if (phaseOn && !s_buzzerOn) { buzzerTone(BUZZER_TONE_HZ); s_buzzerOn = true; }
    if (!phaseOn && s_buzzerOn) { buzzerOff(); s_buzzerOn = false; }
    ledSet(phaseOn, false, false);
  } else if (chirping) {
    // One-shot "old reading" alert: single beep + yellow LED (R+G).
    if (!s_buzzerOn) { buzzerTone(BUZZER_TONE_HZ); s_buzzerOn = true; }
    ledSet(true, true, false);
  } else {
    if (s_buzzerOn) { buzzerOff(); s_buzzerOn = false; }
    if (anyAlarm && alarmSnoozed()) ledSet(true, false, false);  // snoozed reminder
    else                            ledOff();
  }

  return anyAlarm;
}
