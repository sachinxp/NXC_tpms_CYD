// =============================================================================
//  test_decode.cpp — Host unit tests for the pure decode + status logic.
//
//  Run on your PC (no board needed):
//      g++ -std=c++17 -I src test/test_decode.cpp src/decode.cpp -o build_test
//      ./build_test
//
//  Verifies the acceptance criterion:
//      raw "...1F 21 8C"  ->  33 PSI / 30 C
//  plus rejection of malformed packets and the per-tyre status derivation.
// =============================================================================
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cassert>

#include "config.h"
#include "types.h"
#include "logic.h"
#include "decode.h"

static int g_fail = 0;
#define CHECK(cond, msg) do { \
  if (!(cond)) { printf("  FAIL: %s\n", msg); g_fail++; } \
  else         { printf("  ok  : %s\n", msg); } } while (0)

// Build the documented 25-byte NimBLE manufacturer-data packet.
//   4C 00 | 02 | 15 | FF..(16)..E0 | 5D 1D | 1F | PP | TT
static size_t buildPacket(uint8_t* b, uint8_t pp, uint8_t tt) {
  size_t i = 0;
  b[i++] = 0x4C; b[i++] = 0x00;          // Apple company ID
  b[i++] = 0x02; b[i++] = 0x15;          // iBeacon type + length
  for (int k = 0; k < 15; ++k) b[i++] = 0xFF;
  b[i++] = 0xE0;                          // 16th UUID byte
  b[i++] = 0x5D; b[i++] = 0x1D;          // Major
  b[i++] = 0x1F;                          // Minor high
  b[i++] = pp;                            // pressure (index 23)
  b[i++] = tt;                            // temperature (index 24)
  return i;                               // == 25
}

int main() {
  PacketFormat fmt;   // defaults: length 25, pIdx 23, tIdx 24, tempOffset 110
  printf("== decode ==\n");

  uint8_t pkt[32];
  size_t n = buildPacket(pkt, 0x21, 0x8C);
  CHECK(n == 25, "packet length is 25");

  float psi; int tempC;
  bool ok = tpmsDecode(pkt, n, fmt, psi, tempC);
  CHECK(ok, "well-formed packet decodes");
  CHECK((int)lround(psi) == 33, "pressure 0x21 -> 33 PSI");
  CHECK(tempC == 30, "temp 0x8C(140) - 110 -> 30 C");

  // boundary / another value
  n = buildPacket(pkt, 0x00, 0x6E);            // 0 PSI, 110-110=0 C
  ok = tpmsDecode(pkt, n, fmt, psi, tempC);
  CHECK(ok && (int)lround(psi) == 0 && tempC == 0, "0x00/0x6E -> 0 PSI / 0 C");

  n = buildPacket(pkt, 0xFF, 0xFF);            // 255 PSI, 255-110=145 C
  ok = tpmsDecode(pkt, n, fmt, psi, tempC);
  CHECK(ok && (int)lround(psi) == 255 && tempC == 145, "0xFF/0xFF -> 255 PSI / 145 C");

  // rejections
  buildPacket(pkt, 0x21, 0x8C);
  CHECK(!tpmsDecode(pkt, 24, fmt, psi, tempC), "wrong length rejected");
  pkt[0] = 0x4D;
  CHECK(!tpmsDecode(pkt, 25, fmt, psi, tempC), "wrong company ID rejected");
  CHECK(!tpmsDecode(nullptr, 25, fmt, psi, tempC), "null pointer rejected");

  printf("== unit conversions ==\n");
  CHECK(fabs(psiToBar(33.0f) - 2.275f) < 0.01f, "33 PSI ~= 2.28 BAR");
  CHECK(fabs(cToF(30.0f) - 86.0f) < 0.01f, "30 C == 86 F");

  printf("== status derivation ==\n");
  AlarmConfig al;          // low 28, high 40, highTemp 75
  Settings st;             // stale 8s, dead 120s
  SensorConfig sc; strcpy(sc.mac, "aa:bb:cc:dd:ee:ff"); sc.enabled = true;
  TyreReading rd; rd.everSeen = true;
  uint32_t now = 1000000;

  rd.pressurePsi = 33; rd.tempC = 30; rd.lastSeenMs = now - 1000;   // fresh, OK
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_NORMAL, "normal in-range -> NORMAL");

  rd.pressurePsi = 20;                                              // low PSI
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_ALARM, "low PSI -> ALARM");

  rd.pressurePsi = 50;                                              // high PSI
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_ALARM, "high PSI -> ALARM");

  rd.pressurePsi = 33; rd.tempC = 90;                               // high temp
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_ALARM, "high temp -> ALARM");

  rd.tempC = 30; rd.lastSeenMs = now - 10000;                       // 10s old
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_STALE, "10s old -> STALE");

  rd.lastSeenMs = now - 130000;                                     // 130s old
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_NO_SIGNAL, "130s old -> NO_SIGNAL");

  rd.everSeen = false;
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_NO_SIGNAL, "never seen -> NO_SIGNAL");

  sc.mac[0] = '\0';
  CHECK(deriveStatus(sc, rd, al, st, now) == ST_UNASSIGNED, "no MAC -> UNASSIGNED");

  printf("\n%s (%d failure%s)\n", g_fail ? "TESTS FAILED" : "ALL TESTS PASSED",
         g_fail, g_fail == 1 ? "" : "s");
  return g_fail ? 1 : 0;
}
