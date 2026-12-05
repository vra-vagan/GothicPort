#pragma once

#include <cstdint>

namespace gp {

extern const uint8_t kBinkScan[64];
extern const uint8_t kBinkTreeCodes[16][16];
extern const uint8_t kBinkTreeLengths[16][16];
extern const uint8_t kBinkPatterns[16][64];
extern const int32_t kBinkIntraQuant[16][64];
extern const int32_t kBinkInterQuant[16][64];
extern const uint16_t kBinkAudioCriticalFrequencies[25];

}
