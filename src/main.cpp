// =============================================================================
//  main.cpp — NX TPMS standalone receiver (ESP32-2432S028R "CYD").
//
//  setup():  bring up storage -> hardware -> display(+touch cal) -> BLE -> UI.
//  loop():   keep BLE scanning, run the alarm engine, apply auto-brightness,
//            and service the UI. BLE advertisement decoding happens in NimBLE's
//            own task (see ble_tpms.cpp), so the UI loop is never blocked.
//
//  Core layout: NimBLE host/scan task runs on core 0; Arduino loop() (UI +
//  alarms) runs on core 1. They share state via the bleLock() mutex.
// =============================================================================
#include <Arduino.h>
#include "config.h"
#include "storage.h"
#include "hardware.h"
#include "display.h"
#include "ble_tpms.h"
#include "alarm.h"
#include "ui.h"
#include "logic.h"
#include "webconfig.h"

static void serialDebug() {
  static uint32_t last = 0;
  if (millis() - last < 3000) return;
  last = millis();

  uint32_t now = millis();
  Serial.printf("[NX-TPMS] scanning=%d pkts=%lu\n",
                (int)bleScanning(), (unsigned long)bleTpmsPacketCount());
  bleLock();
  for (int p = 0; p < POS_COUNT; ++p) {
    if (!g_sensors[p].mac[0]) continue;
    uint8_t st = deriveStatus(g_sensors[p], g_readings[p], g_alarm, g_settings, now);
    Serial.printf("  %-2s %-17s  %5.1f PSI  %3d C  age=%lus  %s\n",
                  posShort(p), g_sensors[p].mac, g_readings[p].pressurePsi,
                  g_readings[p].tempC,
                  g_readings[p].everSeen ? (now - g_readings[p].lastSeenMs) / 1000UL : 0UL,
                  statusText(st));
  }
  bleUnlock();
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n[NX-TPMS] boot");

  storageBegin();     // load persisted config (or write defaults)
  hwBegin();          // RGB LED, buzzer, LDR
  buzzerStartupTone();// short power-on chime
  displayBegin();     // panel + backlight + touch calibration
  webBegin();         // BOOT-button Wi-Fi setup portal (configures the pin)
  bleBegin();         // NimBLE continuous scan (callbacks on core 0)
  alarmBegin();
  uiBegin();

  Serial.println("[NX-TPMS] ready");
}

void loop() {
  bleEnsureScanning();   // restart scan if it ever stops
  alarmTick();           // buzzer + RGB LED + snooze

  // BOOT button starts the Wi-Fi setup portal (stays up until reboot). The
  // screen shows the connection-info page briefly, then returns to the normal
  // dashboard while the AP keeps serving in the background.
  static bool prevInfo = false;
  webTick();
  bool info = webShowingInfo();
  if (!info && prevInfo) uiBegin();   // info screen dismissed -> repaint dashboard
  prevInfo = info;

  if (!info) {
    // Auto-brightness from the LDR (~2 Hz), if enabled.
    static uint32_t lastBright = 0;
    if (g_settings.autoBrightness && millis() - lastBright > 500) {
      lastBright = millis();
      displaySetBrightness(ldrToBrightness());
    }
    uiTick();             // touch + render
  }

  serialDebug();
  delay(5);               // yield to other tasks
}
