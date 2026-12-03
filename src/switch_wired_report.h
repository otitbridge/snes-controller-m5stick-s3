#pragma once
#include <stdint.h>

namespace SwitchWired {
struct Report {
  uint16_t buttons = 0;
  uint8_t hat = 8, lx = 128, ly = 128, rx = 128, ry = 128, vendor = 0;
};
static_assert(sizeof(Report) == 8, "Switch wired input is eight bytes");

inline uint8_t hatDirection(int dx, int dy) {
  constexpr uint8_t hats[3][3] = {{7,0,1},{6,8,2},{5,4,3}};
  return hats[dy+1][dx+1];
}

inline Report snesReport(uint16_t pressed) {
  // SNES shift register: B, Y, SELECT, START, up, down, left, right, A, X, L, R.
  // PowerA trigger bits 6/7 map to Select/Start in Delta's SNES defaults.
  constexpr uint16_t outputs[] = {
      1u << 2, 1u << 3, 1u << 6, 1u << 7, 0, 0, 0, 0,
      1u << 1, 1u << 0, 1u << 4, 1u << 5};
  Report report;
  for (unsigned i = 0; i < sizeof(outputs) / sizeof(outputs[0]); ++i) {
    if (pressed & (1u << i)) report.buttons |= outputs[i];
  }
  const int dx = ((pressed >> 7) & 1) - ((pressed >> 6) & 1);
  const int dy = ((pressed >> 5) & 1) - ((pressed >> 4) & 1);
  report.hat = hatDirection(dx, dy);
  return report;
}
}  // namespace SwitchWired
