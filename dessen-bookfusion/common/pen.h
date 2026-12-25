// A round pen: lines and arcs with round caps and joins, any weight.
#pragma once
#include "launcher.h"

// sin(0..90 degrees), Q14.
static const short SIN[91] = {
    0, 286, 572, 857, 1143, 1428, 1713, 1997, 2280, 2563, 2845, 3126, 3406,
    3686, 3964, 4240, 4516, 4790, 5063, 5334, 5604, 5872, 6138, 6402, 6664, 6924,
    7182, 7438, 7692, 7943, 8192, 8438, 8682, 8923, 9162, 9397, 9630, 9860, 10087,
    10311, 10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365, 12551, 12733,
    12911, 13085, 13255, 13421, 13583, 13741, 13894, 14044, 14189, 14330, 14466, 14598, 14726,
    14849, 14968, 15082, 15191, 15296, 15396, 15491, 15582, 15668, 15749, 15826, 15897, 15964,
    16026, 16083, 16135, 16182, 16225, 16262, 16294, 16322, 16344, 16362, 16374, 16382, 16384,
};
static inline int sinQ14(int deg) {
  deg %= 360;
  if (deg <= 90) return SIN[deg];
  if (deg <= 180) return SIN[180 - deg];
  if (deg <= 270) return -SIN[deg - 180];
  return -SIN[360 - deg];
}
static inline int cosQ14(int deg) { return sinQ14(deg + 90); }

#define ARC_STEP 6

static inline void penDot(int x, int y, int r) {
  dsn_fill_round(x - r, y - r, 2 * r + 1, 2 * r + 1, DSN_BLACK, r, DSN_CORNERS_ALL);
}
// Upright and level lines are one rounded bar; the rest is a dot per pixel, as
// wider steps leave the edge scalloped.
static inline void penLine(int x0, int y0, int x1, int y1, int r) {
  const int dx = x1 - x0, dy = y1 - y0, len = imax(iabs(dx), iabs(dy));
  if (dx == 0 || dy == 0) {
    dsn_fill_round(imin(x0, x1) - r, imin(y0, y1) - r, iabs(dx) + 2 * r + 1, iabs(dy) + 2 * r + 1, DSN_BLACK, r,
                   DSN_CORNERS_ALL);
    return;
  }
  for (int i = 0; i <= len; i++) penDot(x0 + dx * i / len, y0 + dy * i / len, r);
}
// An arc from a to b degrees.
static inline void penArc(int cx, int cy, int rx, int ry, int a, int b, int r) {
  int px = 0, py = 0;
  for (int deg = a;; deg = imin(deg + ARC_STEP, b)) {
    const int x = cx + (rx * cosQ14(deg) + 8192) / 16384, y = cy + (ry * sinQ14(deg) + 8192) / 16384;
    if (deg > a) penLine(px, py, x, y, r);
    px = x;
    py = y;
    if (deg >= b) return;
  }
}
