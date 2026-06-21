// =============================================================================
//  types.h — Data model: tyre positions, persisted config, runtime readings.
// =============================================================================
#pragma once
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------
//  Tyre positions (order is persisted — do not reorder casually)
// ---------------------------------------------------------------------------
enum TyrePosition : uint8_t {
  FRONT_LEFT = 0,
  FRONT_RIGHT,
  REAR_LEFT,
  REAR_RIGHT,
  SPARE,
  POS_COUNT
};

static inline const char* posShort(uint8_t p) {
  switch (p) {
    case FRONT_LEFT:  return "FL";
    case FRONT_RIGHT: return "FR";
    case REAR_LEFT:   return "RL";
    case REAR_RIGHT:  return "RR";
    case SPARE:       return "SP";
    default:          return "??";
  }
}
static inline const char* posName(uint8_t p) {
  switch (p) {
    case FRONT_LEFT:  return "Front Left";
    case FRONT_RIGHT: return "Front Right";
    case REAR_LEFT:   return "Rear Left";
    case REAR_RIGHT:  return "Rear Right";
    case SPARE:       return "Spare";
    default:          return "?";
  }
}

// ---------------------------------------------------------------------------
//  Per-tyre status (derived each tick)
// ---------------------------------------------------------------------------
enum TyreStatus : uint8_t {
  ST_UNASSIGNED = 0,  // no MAC mapped to this position
  ST_NO_SIGNAL,       // assigned but never / not for > deadSec
  ST_STALE,           // last packet older than staleSec
  ST_NORMAL,          // fresh and within thresholds
  ST_ALARM            // fresh but low/high PSI or high temp
};

// ---------------------------------------------------------------------------
//  Persisted structures
// ---------------------------------------------------------------------------
struct SensorConfig {          // one per tyre position
  char mac[18];                // "AA:BB:CC:DD:EE:FF" lower-case, "" = unassigned
  bool enabled;
};

struct AlarmConfig {
  float lowPsi    = 26.0f;   // low-pressure alarm
  float highPsi   = 36.0f;   // high-pressure alarm
  int   highTempC = 80;      // high-temperature alarm
  int   snoozeMin = 5;       // snooze duration (minutes)
};

struct Settings {
  bool     unitBar        = false;  // false=PSI, true=BAR
  bool     unitFahr       = false;  // false=°C,  true=°F
  uint8_t  brightness     = 200;    // 0–255 backlight (Medium)
  bool     autoBrightness = false;  // drive brightness from the LDR
  uint16_t staleSec       = 300;    // age > this -> "old reading"  (5 min)
  uint16_t deadSec        = 600;    // age > this -> "no signal"   (10 min)
};

// ---------------------------------------------------------------------------
//  Runtime (not persisted) reading per tyre
// ---------------------------------------------------------------------------
struct TyreReading {
  float    pressurePsi = 0;
  int      tempC       = 0;
  uint32_t lastSeenMs  = 0;     // millis() of last matched packet; 0 = never
  bool     muted       = false; // per-tyre mute (excludes from alarm)
  bool     everSeen    = false;
};

// ---------------------------------------------------------------------------
//  A sensor seen during the discovery/pair scan
// ---------------------------------------------------------------------------
struct DiscoveredSensor {
  char     mac[18];
  float    pressurePsi;
  int      tempC;
  int8_t   rssi;
  uint32_t lastSeenMs;
};
#define MAX_DISCOVERED 16

// Lower-case, normalise a MAC string in place (NimBLE returns lower-case already).
static inline void normaliseMac(char* mac) {
  for (char* p = mac; *p; ++p)
    if (*p >= 'A' && *p <= 'Z') *p += 32;
}
static inline bool macEqual(const char* a, const char* b) {
  // case-insensitive compare of two MAC strings
  if (!a || !b) return false;
  for (int i = 0; i < 18; ++i) {
    char ca = a[i], cb = b[i];
    if (ca >= 'A' && ca <= 'Z') ca += 32;
    if (cb >= 'A' && cb <= 'Z') cb += 32;
    if (ca != cb) return false;
    if (ca == 0) return true;
  }
  return true;
}
