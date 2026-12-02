#pragma once
#include <stdint.h>

namespace UsbKeyboard {
void begin();
void update(uint16_t buttons);
}
