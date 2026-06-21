// =============================================================================
//  storage.cpp — NVS persistence via Preferences.
// =============================================================================
#include "storage.h"
#include "ble_tpms.h"   // g_fmt (PacketFormat)
#include <Preferences.h>

SensorConfig g_sensors[POS_COUNT];
AlarmConfig  g_alarm;
Settings     g_settings;

static Preferences prefs;
static const char* NS = "nxtpms";

// Bump if the persisted layout/defaults change; mismatched versions are
// re-defaulted on boot. (v2: low 26 / high 36 PSI, 80 C, 5min/10min timing.)
static const uint32_t STORE_VERSION = 2;

void storageBegin() {
  // sensible empty defaults
  for (int i = 0; i < POS_COUNT; ++i) {
    g_sensors[i].mac[0] = '\0';
    g_sensors[i].enabled = true;
  }

  prefs.begin(NS, /*readOnly=*/false);
  uint32_t ver = prefs.getUInt("ver", 0);

  if (ver == STORE_VERSION) {
    prefs.getBytes("sensors", g_sensors, sizeof(g_sensors));
    prefs.getBytes("alarm",   &g_alarm,  sizeof(g_alarm));
    prefs.getBytes("settings",&g_settings, sizeof(g_settings));
    if (prefs.getBytesLength("packet") == sizeof(g_fmt))
      prefs.getBytes("packet", &g_fmt, sizeof(g_fmt));   // else keep defaults
  } else {
    // first boot or upgrade: write current defaults
    prefs.putUInt("ver", STORE_VERSION);
    prefs.putBytes("sensors", g_sensors,  sizeof(g_sensors));
    prefs.putBytes("alarm",   &g_alarm,   sizeof(g_alarm));
    prefs.putBytes("settings",&g_settings,sizeof(g_settings));
    prefs.putBytes("packet",  &g_fmt,     sizeof(g_fmt));
  }
  prefs.end();
}

void storageSavePacket() {
  prefs.begin(NS, false);
  prefs.putBytes("packet", &g_fmt, sizeof(g_fmt));
  prefs.end();
}

void storageSaveSensors() {
  prefs.begin(NS, false);
  prefs.putBytes("sensors", g_sensors, sizeof(g_sensors));
  prefs.end();
}

void storageSaveAlarm() {
  prefs.begin(NS, false);
  prefs.putBytes("alarm", &g_alarm, sizeof(g_alarm));
  prefs.end();
}

void storageSaveSettings() {
  prefs.begin(NS, false);
  prefs.putBytes("settings", &g_settings, sizeof(g_settings));
  prefs.end();
}

void storageFactoryReset() {
  for (int i = 0; i < POS_COUNT; ++i) {
    g_sensors[i].mac[0] = '\0';
    g_sensors[i].enabled = true;
  }
  storageSaveSensors();
}

bool storageLoadTouchCal(uint16_t cal[8]) {
  prefs.begin(NS, true);
  size_t n = prefs.getBytesLength("touchcal");
  bool ok = false;
  if (n == sizeof(uint16_t) * 8) {
    prefs.getBytes("touchcal", cal, n);
    ok = true;
  }
  prefs.end();
  return ok;
}

void storageSaveTouchCal(const uint16_t cal[8]) {
  prefs.begin(NS, false);
  prefs.putBytes("touchcal", cal, sizeof(uint16_t) * 8);
  prefs.end();
}
