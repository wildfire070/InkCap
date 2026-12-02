#pragma once

#include <stdint.h>

// 4x4 Bayer matrix for ordered dithering
inline constexpr uint8_t bayer4x4[4][4] = {
    {0, 8, 2, 10},
    {12, 4, 14, 6},
    {3, 11, 1, 9},
    {15, 7, 13, 5},
};

// Final monochrome pixels use the cache's black/white endpoints, not shades.
inline uint8_t quantizeGrayToMono(uint8_t gray, int x, int y, bool dither) {
  const int threshold = dither ? bayer4x4[y & 3][x & 3] * 16 + 8 : 128;
  return gray < threshold ? 0 : 3;
}

// Divide the full 8-bit range into four equally sized display levels.
inline uint8_t quantizeGrayTo4Level(uint8_t gray) { return gray >> 6; }

namespace bayer4Detail {

// A cell's offset, (bayer - 8) * 5, is -40..35: about half the quantization step of 64 either way.
constexpr int kLowestOffset = -40;
constexpr int kOffsetSpan = 75;

// What applyBayerDither4Level() reads. The level of clamp(gray + offset) depends on the sum alone: the steps at 64, 128
// and 192 all lie inside 0..255, so the clamp never moves a sum across one. So a cell keeps its offset, shifted to
// 0..75, and `level` holds the level of every sum from -40 to 290, shifted the same way: per pixel two table reads
// (91 bytes, in flash) where the clamps and the quantization took compares and branches, for every pixel of every
// decoded picture. Ported from Witchhunt Reader (4ceab1368) via KatiePoint/crosspoint-reader, with our thresholds,
// so the .pxc bytes do not change.
struct Tables {
  uint8_t offset[4][4];
  uint8_t level[256 + kOffsetSpan];
};

constexpr uint8_t quantizeGray4Level(const int gray) { return gray < 64 ? 0 : gray < 128 ? 1 : gray < 192 ? 2 : 3; }

constexpr Tables makeTables() {
  Tables t{};
  for (int y = 0; y < 4; y++) {
    for (int x = 0; x < 4; x++) {
      t.offset[y][x] = static_cast<uint8_t>((bayer4x4[y][x] - 8) * 5 - kLowestOffset);
    }
  }
  for (int i = 0; i < 256 + kOffsetSpan; i++) {
    int sum = i + kLowestOffset;
    if (sum < 0) sum = 0;
    if (sum > 255) sum = 255;
    t.level[i] = quantizeGray4Level(sum);
  }
  return t;
}

inline constexpr Tables kTables = makeTables();

}  // namespace bayer4Detail

// Apply Bayer dithering and quantize to 4 levels (0-3): the level of clamp(gray + (bayer - 8) * 5) with steps at
// 64, 128 and 192. Stateless - works correctly with any pixel processing order.
inline uint8_t applyBayerDither4Level(uint8_t gray, int x, int y) {
  return bayer4Detail::kTables.level[gray + bayer4Detail::kTables.offset[y & 3][x & 3]];
}
