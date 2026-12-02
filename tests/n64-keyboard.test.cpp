#define N64_MONITOR
#include "../src/keyboard_state.h"
#include <cassert>

int main() {
  const uint8_t usages[] = {79,80,81,82,40,7,29,27,15,13,14,12,26,20};
  for (unsigned i = 0; i < 14; ++i) {
    auto report = Keyboard::makeReport(1u << i);
    assert(report.keys[0] == usages[i] && report.keys[1] == 0);
  }
  auto overflow = Keyboard::makeReport(0x3fff);
  assert(memcmp(overflow.keys, usages, 6) == 0);
  auto remaining = Keyboard::makeReport(0x3f00);
  assert(memcmp(remaining.keys, usages + 8, 6) == 0);

  Keyboard::State state;
  Keyboard::Report last;
  unsigned sends = 0;
  auto send = [&](const Keyboard::Report &report) {
    last = report;
    ++sends;
    return true;
  };
  const Keyboard::Report neutral;
  state.update(1u << 7, 1, true, send);
  assert(!memcmp(&last, &neutral, sizeof(last)));
  state.update(1u << 7, 1, true, send);
  assert(last.keys[0] == 0x1b); // A held when the host connects.
  state.update(0, 2, false, send);
  assert(sends == 2);
  state.update(1u << 5, 3, true, send);
  assert(!memcmp(&last, &neutral, sizeof(last)));
  state.update(1u << 5, 3, true, send);
  assert(last.keys[0] == 0x07 && sends == 4); // Only Z held on reconnect.
}
