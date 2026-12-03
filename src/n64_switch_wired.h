// GP2040-CE Switch mode (Pokken wired controller format).
#pragma once
#include <USB.h>
#include <tusb.h>
#include "esp32-hal-tinyusb.h"
#include <atomic>

namespace SwitchWired {
// Report layout from GP2040-CE, SwitchDescriptors.h (MIT, Jason Skuby).
constexpr uint8_t descriptor[] = {
  0x05,1, 0x09,5, 0xa1,1,
  0x15,0, 0x25,1, 0x35,0, 0x45,1, 0x75,1, 0x95,16,
  0x05,9, 0x19,1, 0x29,16, 0x81,2, // buttons
  0x05,1, 0x25,7, 0x46,0x3b,1, 0x75,4, 0x95,1, 0x65,0x14,
  0x09,0x39, 0x81,0x42, 0x65,0, 0x95,1, 0x81,1, // hat and padding
  0x26,0xff,0, 0x46,0xff,0, 0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
  0x75,8, 0x95,4, 0x81,2, // sticks
  0x06,0,0xff, 0x09,0x20, 0x95,1, 0x81,2, 0x0a,0x21,0x26, 0x95,8, 0x91,2, 0xc0
};
struct Report {
  uint16_t buttons = 0;
  uint8_t hat = 8, lx = 128, ly = 128, rx = 128, ry = 128, vendor = 0;
};
static_assert(sizeof(Report) == 8, "Switch wired input is eight bytes");
static Report current;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static std::atomic<unsigned> completed{0};

inline uint16_t interfaceDescriptor(uint8_t *dst, uint8_t *itf) {
  // One HID interface, interrupt OUT 2 and IN 1, 64 bytes at 1 ms.
  const uint8_t config[] = {TUD_HID_INOUT_DESCRIPTOR(*itf, 0, HID_ITF_PROTOCOL_NONE,
      sizeof(descriptor), 0x02, 0x81, 64, 1)};
  ++*itf;
  memcpy(dst, config, sizeof(config));
  return sizeof(config);
}
inline void begin() {
#if defined(N64_SWITCH_POWERA)
  USB.VID(0x20d6);
  USB.PID(0xa711);
  USB.firmwareVersion(0x0510); // bcdDevice used by the PowerA Wired profile.
#elif defined(N64_SWITCH_HORIPAD)
  USB.VID(0x0f0d);
  USB.PID(0x00c1); // HORIPAD for Nintendo Switch (analog sticks)
#else
  USB.VID(0x0f0d);
  USB.PID(0x0092); // Pokken wired controller
#endif
  USB.productName("N64 Switch Wired");
  USB.usbAttributes(0x80);
  ESP_ERROR_CHECK(tinyusb_enable_interface(USB_INTERFACE_HID, TUD_HID_INOUT_DESC_LEN, interfaceDescriptor));
}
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
  constexpr uint8_t hats[3][3] = {{7,0,1},{6,8,2},{5,4,3}};
  report.hat = hats[dy+1][dx+1];
  portENTER_CRITICAL(&lock);
  current = report;
  portEXIT_CRITICAL(&lock);
  tud_hid_report(0, &report, sizeof(report));
}
}

extern "C" const uint8_t *tud_hid_descriptor_report_cb(uint8_t) {
  return SwitchWired::descriptor;
}
extern "C" uint16_t tud_hid_get_report_cb(uint8_t, uint8_t id, hid_report_type_t type,
    uint8_t *dst, uint16_t length) {
  using namespace SwitchWired;
  if (id || type != HID_REPORT_TYPE_INPUT) return 0;
  length = std::min<uint16_t>(length, sizeof(current));
  portENTER_CRITICAL(&lock);
  memcpy(dst, &current, length);
  portEXIT_CRITICAL(&lock);
  return length;
}
extern "C" void tud_hid_report_complete_cb(uint8_t, const uint8_t *, uint16_t length) {
  if (length == sizeof(SwitchWired::Report)) ++SwitchWired::completed;
}
