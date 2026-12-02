#pragma once
#include <Arduino.h>

namespace WebMonitor {
#ifdef N64_MONITOR
constexpr const char* kSsid = "N64-Monitor";
#else
constexpr const char* kSsid = "SNES-Monitor";
#endif
constexpr const char* kPassword = "12345678";
constexpr const char* kAddress = "192.168.4.1";
bool begin(uint16_t initialButtons);
// Never waits for a network client. Called from the input/display task only.
#ifdef N64_MONITOR
void publish(uint16_t buttons, int8_t x, int8_t y, bool connected);
#else
void publish(uint16_t buttons);
#endif
}  // namespace WebMonitor
