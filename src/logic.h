// =============================================================================
//  logic.h — Pure per-tyre status derivation (no hardware/BLE deps).
//  Unit-tested on host (test/test_decode.cpp).
// =============================================================================
#pragma once
#include "types.h"

// 'now' and lastSeenMs are millis() values (ms). staleSec/deadSec in seconds.
static inline uint8_t deriveStatus(const SensorConfig& sc,
                                   const TyreReading&  rd,
                                   const AlarmConfig&  al,
                                   const Settings&     st,
                                   uint32_t now) {
  if (sc.mac[0] == '\0' || !sc.enabled) return ST_UNASSIGNED;
  if (!rd.everSeen)                      return ST_NO_SIGNAL;

  uint32_t age = now - rd.lastSeenMs;          // ms (wrap-safe for our ranges)
  if (age > (uint32_t)st.deadSec  * 1000UL)   return ST_NO_SIGNAL;
  if (age > (uint32_t)st.staleSec * 1000UL)   return ST_STALE;

  if (rd.pressurePsi < al.lowPsi  ||
      rd.pressurePsi > al.highPsi ||
      rd.tempC       > al.highTempC) return ST_ALARM;

  return ST_NORMAL;
}

// True if this tyre should contribute to the audible/visual alarm.
//  - pressure/temperature out of range (ST_ALARM), or
//  - signal lost AFTER the tyre had been seen (no-signal timeout). A tyre that
//    was never seen since boot does not alarm (it is simply not connected yet).
static inline bool tyreAlarming(const SensorConfig& sc, const TyreReading& rd,
                                const AlarmConfig& al, const Settings& st,
                                uint32_t now) {
  if (rd.muted) return false;
  uint8_t s = deriveStatus(sc, rd, al, st, now);
  if (s == ST_ALARM) return true;
  if (s == ST_NO_SIGNAL && rd.everSeen) return true;
  return false;
}
