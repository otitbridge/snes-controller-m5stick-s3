#pragma once
#include "switch_wired.h"

namespace SwitchWired {
#if defined(N64_SWITCH_POWERA)
// Delta's N64 core scales a full stick axis back to 80 Joybus units.
inline uint8_t powerAStickAxis(int value) {
  constexpr int n64Range = 80;
  value = std::max(-n64Range, std::min(n64Range, value));
  return ((value + n64Range) * 255 + n64Range) / (2 * n64Range);
}
#endif

inline void send(unsigned mask, int x, int y) {
  Report report;
  // N64 input order: START, Z, B, A, C-right, C-left, C-down, C-up, R, L.
#if defined(N64_SWITCH_POWERA)
  // Delta's default N64 profile uses the right stick for the four C buttons.
  // In each Joybus pair the low bit is positive (right/down), the high bit negative.
  constexpr uint8_t cAxis[] = {128, 255, 0, 128};
  report.rx = cAxis[(mask >> 8) & 3];
  report.ry = cAxis[(mask >> 10) & 3];
  report.lx = powerAStickAxis(x);
  report.ly = powerAStickAxis(-y);
  constexpr uint16_t buttonMasks[] = {
      1u << 9, 1u << 6, 1u << 2, 1u << 1, 0, 0, 0, 0, 1u << 5, 1u << 4};
#else
  report.lx = 128 + x;
  report.ly = std::min(255, 128 - y);
  constexpr uint16_t buttonMasks[] = {
      1u << 9, 1u << 6, 1u << 1, 1u << 2, 1u << 7, 1u << 0,
      1u << 8, 1u << 3, 1u << 5, 1u << 4};
#endif
  unsigned inputBit = 1u << 4;
  for (const auto output : buttonMasks) {
    if (mask & inputBit) report.buttons |= output;
    inputBit <<= 1;
  }
  int dx = !!(mask & 1) - !!(mask & 2);
  int dy = !!(mask & 4) - !!(mask & 8);
  report.hat = hatDirection(dx, dy);
  sendReport(report);
}
}  // namespace SwitchWired
