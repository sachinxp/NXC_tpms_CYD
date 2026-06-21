// =============================================================================
//  ble_tpms.h — Continuous BLE scan, iBeacon TPMS decode, MAC->tyre matching.
//
//  NimBLE delivers advertisements on its own host task (effectively core 0), so
//  scanning never blocks the UI loop. The scan callback writes into shared,
//  mutex-protected state: g_readings[] (per-tyre live values) and a small
//  discovery buffer used by the pairing screen.
//
//  Always access g_readings[] and the discovery snapshot under bleLock()/
//  bleUnlock(). g_sensors[] (the MAC mapping) is also read here, so the UI must
//  take the same lock when editing pairings.
// =============================================================================
#pragma once
#include "types.h"
#include "config.h"
#include "decode.h"   // tpmsDecode()

extern TyreReading g_readings[POS_COUNT];
extern PacketFormat g_fmt;          // active packet format (editable in code/UI)

void bleBegin();                    // init NimBLE + start continuous scan
bool bleScanning();                 // true while a scan is active
void bleEnsureScanning();           // restart scan if it stopped (call from loop)

void bleLock();
void bleUnlock();

// (tpmsDecode is declared in decode.h, included above.)

// ---- Discovery buffer (pairing screen) -------------------------------------
//  Copy a snapshot of currently-discovered sensors into 'out' (caller array of
//  MAX_DISCOVERED). Returns the count. Entries older than maxAgeMs are dropped.
int  bleGetDiscovered(DiscoveredSensor out[MAX_DISCOVERED], uint32_t maxAgeMs);
void bleClearDiscovered();
void bleRemoveDiscovered(const char* mac);   // drop one entry (e.g. once assigned)

// Total advertisements decoded as TPMS since boot (diagnostics).
uint32_t bleTpmsPacketCount();
