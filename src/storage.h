// =============================================================================
//  storage.h — Persistent config in NVS (Preferences, namespace "nxtpms").
//
//  Holds the three persisted structures as globals and load/save helpers.
//  Mutation of g_sensors[] must be done under bleLock()/bleUnlock() because the
//  BLE scan task (other core) reads the MAC mapping. The UI thread is the only
//  writer.
// =============================================================================
#pragma once
#include "types.h"

extern SensorConfig g_sensors[POS_COUNT];
extern AlarmConfig  g_alarm;
extern Settings     g_settings;

void storageBegin();          // load all (or write defaults on first boot)
void storageSaveSensors();    // persist g_sensors[]
void storageSaveAlarm();      // persist g_alarm
void storageSaveSettings();   // persist g_settings
void storageSavePacket();     // persist g_fmt (packet format)
void storageFactoryReset();   // wipe sensor pairings (keep thresholds/units)

// Touch calibration data (XPT2046) — 8 uint16_t as produced by LovyanGFX
// calibrateTouch(). Returns false if none stored.
bool storageLoadTouchCal(uint16_t cal[8]);
void storageSaveTouchCal(const uint16_t cal[8]);
