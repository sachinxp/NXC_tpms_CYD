// =============================================================================
//  decode.h — Pure TPMS packet decoder (no Arduino / NimBLE deps).
//  Kept separate so it can be unit-tested on a host PC (test/test_decode.cpp).
// =============================================================================
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "config.h"

// Returns false unless 'data' is a well-formed TPMS iBeacon packet for 'fmt'.
bool tpmsDecode(const uint8_t* data, size_t len, const PacketFormat& fmt,
                float& psiOut, int& tempCOut);
