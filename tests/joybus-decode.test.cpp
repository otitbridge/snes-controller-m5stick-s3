#include "../include/joybus_decode.h"
#include <cassert>
#include <initializer_list>
#include <cstring>

int main() {
  const uint8_t expected[] = {0xa5, 0x38, 0xb5, 0x4c};
  for (bool idlePrefix : {false, true}) {
    joybus_symbol_t symbols[43] = {};
    for (int i = 0; i < 42; ++i) {
      bool one = i >= 7;
      if (i >= 9 && i < 41)
        one = expected[(i - 9) / 8] & (0x80 >> ((i - 9) % 8));
      uint16_t low = one ? 10 : 30;
      if (idlePrefix) {
        symbols[i].level0 = 1;
        symbols[i].duration0 = 10;
        symbols[i].duration1 = low;
      } else {
        symbols[i] = {low, 0, static_cast<uint16_t>(40 - low), 1};
      }
    }
    uint8_t data[4] = {};
    assert(!joybus_decode(symbols, 43, data));
    assert(!memcmp(data, expected, 4));
    assert(static_cast<int8_t>(data[2]) == -75 && static_cast<int8_t>(data[3]) == 76);
    assert(!strcmp(joybus_decode(symbols, 9, data), "no_reply"));
    assert(!strcmp(joybus_decode(symbols, 32, data), "length"));
  }
}
