// =============================================================================
//  decode.cpp — Pure TPMS packet decoder.
// =============================================================================
#include "decode.h"

bool tpmsDecode(const uint8_t* data, size_t len, const PacketFormat& fmt,
                float& psiOut, int& tempCOut) {
  if (!data) return false;
  if (len != fmt.length) return false;
  // company ID (bytes 0..1) + iBeacon prefix (bytes 2..3)
  if (data[0] != TPMS_COMPANY_ID_LO || data[1] != TPMS_COMPANY_ID_HI) return false;
  if (data[2] != TPMS_IBEACON_TYPE  || data[3] != TPMS_IBEACON_LEN)   return false;
#if REQUIRE_UUID_MARKER
  if (data[4] != TPMS_UUID_MARKER_BYTE0) return false;
#endif
  if (fmt.pIdx >= len || fmt.tIdx >= len) return false;

  psiOut   = (float)data[fmt.pIdx] * fmt.pScale;          // index 23
  tempCOut = (int)data[fmt.tIdx] - fmt.tempOffset;        // index 24 - 110
  return true;
}
