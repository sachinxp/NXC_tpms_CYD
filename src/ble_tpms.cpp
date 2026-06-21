// =============================================================================
//  ble_tpms.cpp — NimBLE-Arduino (1.4.x API) continuous scanner + decoder.
// =============================================================================
#include "ble_tpms.h"
#include "storage.h"
#include "decode.h"
#include <Arduino.h>
#include <NimBLEDevice.h>

TyreReading  g_readings[POS_COUNT];
PacketFormat g_fmt;                    // defaults from config.h

static SemaphoreHandle_t s_mutex = nullptr;
static DiscoveredSensor  s_disc[MAX_DISCOVERED];
static int               s_discCount = 0;
static volatile uint32_t s_pktCount  = 0;
static NimBLEScan*       s_scan       = nullptr;

void bleLock()   { if (s_mutex) xSemaphoreTake(s_mutex, portMAX_DELAY); }
void bleUnlock() { if (s_mutex) xSemaphoreGive(s_mutex); }

uint32_t bleTpmsPacketCount() { return s_pktCount; }

// ---------------------------------------------------------------------------
//  (tpmsDecode lives in decode.cpp — pure, host-testable.)
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
//  Discovery buffer (called under lock)
// ---------------------------------------------------------------------------
static void discUpsert(const char* mac, float psi, int tempC, int8_t rssi) {
  uint32_t now = millis();
  for (int i = 0; i < s_discCount; ++i) {
    if (macEqual(s_disc[i].mac, mac)) {
      s_disc[i].pressurePsi = psi;
      s_disc[i].tempC = tempC;
      s_disc[i].rssi = rssi;
      s_disc[i].lastSeenMs = now;
      return;
    }
  }
  if (s_discCount < MAX_DISCOVERED) {
    DiscoveredSensor& d = s_disc[s_discCount++];
    strncpy(d.mac, mac, sizeof(d.mac)); d.mac[sizeof(d.mac)-1] = '\0';
    d.pressurePsi = psi; d.tempC = tempC; d.rssi = rssi; d.lastSeenMs = now;
  } else {
    // replace the oldest entry
    int oldest = 0;
    for (int i = 1; i < s_discCount; ++i)
      if (s_disc[i].lastSeenMs < s_disc[oldest].lastSeenMs) oldest = i;
    DiscoveredSensor& d = s_disc[oldest];
    strncpy(d.mac, mac, sizeof(d.mac)); d.mac[sizeof(d.mac)-1] = '\0';
    d.pressurePsi = psi; d.tempC = tempC; d.rssi = rssi; d.lastSeenMs = now;
  }
}

int bleGetDiscovered(DiscoveredSensor out[MAX_DISCOVERED], uint32_t maxAgeMs) {
  uint32_t now = millis();
  int n = 0;
  bleLock();
  for (int i = 0; i < s_discCount; ++i) {
    if (now - s_disc[i].lastSeenMs <= maxAgeMs) out[n++] = s_disc[i];
  }
  bleUnlock();
  return n;
}

void bleClearDiscovered() {
  bleLock();
  s_discCount = 0;
  bleUnlock();
}

void bleRemoveDiscovered(const char* mac) {
  bleLock();
  for (int i = 0; i < s_discCount; ++i) {
    if (macEqual(s_disc[i].mac, mac)) {
      // compact: move the last entry into this slot
      s_disc[i] = s_disc[--s_discCount];
      break;
    }
  }
  bleUnlock();
}

// ---------------------------------------------------------------------------
//  Scan callback (runs in NimBLE host task context)
// ---------------------------------------------------------------------------
class TpmsScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* dev) override {
    if (!dev->haveManufacturerData()) return;

    std::string m = dev->getManufacturerData();
    const uint8_t* data = reinterpret_cast<const uint8_t*>(m.data());
    size_t len = m.length();

    float psi; int tempC;
    bool isTpms = tpmsDecode(data, len, g_fmt, psi, tempC);

    // MAC string, lower-case.
    char mac[18];
    std::string a = dev->getAddress().toString();
    strncpy(mac, a.c_str(), sizeof(mac)); mac[sizeof(mac)-1] = '\0';
    normaliseMac(mac);

    int8_t rssi = (int8_t)dev->getRSSI();

    bleLock();

    // Match against assigned positions (accept on MAC even if format is loose,
    // but we still need a valid parse to update values).
    bool matchedAssigned = false;
    for (int p = 0; p < POS_COUNT; ++p) {
      if (g_sensors[p].mac[0] && macEqual(g_sensors[p].mac, mac)) {
        matchedAssigned = true;
        if (isTpms) {
          g_readings[p].pressurePsi = psi;
          g_readings[p].tempC       = tempC;
          g_readings[p].lastSeenMs  = millis();
          g_readings[p].everSeen    = true;
        }
        break;
      }
    }

    // Feed the discovery buffer with TPMS sensors that are NOT already assigned
    // to a tyre — assigned sensors must never appear in the scan/pair list.
    if (isTpms) {
      s_pktCount++;
      if (!matchedAssigned) discUpsert(mac, psi, tempC, rssi);
    }

    bleUnlock();
    (void)matchedAssigned;
  }
};

static TpmsScanCallbacks s_cb;

// ---------------------------------------------------------------------------
//  Lifecycle
// ---------------------------------------------------------------------------
void bleBegin() {
  if (!s_mutex) s_mutex = xSemaphoreCreateMutex();

  for (int i = 0; i < POS_COUNT; ++i) g_readings[i] = TyreReading();

  NimBLEDevice::init("NX-TPMS");
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);   // max RX sensitivity helper

  s_scan = NimBLEDevice::getScan();
  // wantDuplicates=true so repeat adverts keep "last seen" fresh.
  s_scan->setAdvertisedDeviceCallbacks(&s_cb, /*wantDuplicates=*/true);
  s_scan->setActiveScan(true);              // request scan response too
  s_scan->setInterval(100);                 // ms
  s_scan->setWindow(99);                    // ms (near-continuous listening)
  s_scan->setMaxResults(0);                 // callback-only, store nothing

  s_scan->start(0, nullptr, false);         // 0 == scan until stopped
}

bool bleScanning() {
  return s_scan && s_scan->isScanning();
}

void bleEnsureScanning() {
  if (s_scan && !s_scan->isScanning()) {
    s_scan->start(0, nullptr, false);
  }
}
