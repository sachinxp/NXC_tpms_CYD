// =============================================================================
//  alarm.h — Alarm engine: evaluate tyres, drive buzzer + RGB LED, snooze.
// =============================================================================
#pragma once
#include <stdint.h>

void alarmBegin();

// Call frequently from the UI loop. Reads shared state under bleLock(),
// updates buzzer/LED outputs. Returns true if an alarm is currently active
// (i.e. at least one enabled, non-muted tyre is in ALARM).
bool alarmTick();

// True if any tyre is in an alarm condition right now (regardless of snooze).
bool alarmActive();

// Snooze all alarms for AlarmConfig.snoozeMin minutes.
void alarmSnooze();
bool alarmSnoozed();
uint32_t alarmSnoozeRemainingSec();   // 0 if not snoozed
