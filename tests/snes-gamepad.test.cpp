#include "../src/switch_wired_report.h"
#include <cassert>
#include <cstdio>

int main() {
  // For each PowerA output bit 0..7, the corresponding SNES shift-register bit.
  const unsigned sources[] = {9, 8, 0, 1, 10, 11, 2, 3};
  // SNES direction nibble is R,L,D,U (most to least significant).
  const unsigned hats[] = {8, 0, 4, 8, 6, 7, 5, 6, 2, 1, 3, 2, 8, 0, 4, 8};
  for (unsigned mask = 0; mask < 4096; ++mask) {
    const auto report = SwitchWired::snesReport(mask);
    unsigned expectedButtons = 0;
    for (unsigned i = 0; i < 8; ++i) {
      expectedButtons |= ((mask >> sources[i]) & 1) << i;
    }
    assert(report.buttons == expectedButtons);
    assert(report.hat == hats[(mask >> 4) & 15]);
    assert(report.lx == 128 && report.ly == 128);
    assert(report.rx == 128 && report.ry == 128 && report.vendor == 0);
  }
  std::puts("PASS all 4096 SNES input masks");
}
