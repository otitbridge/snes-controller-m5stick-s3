#include "usb_keyboard.h"
#include "keyboard_state.h"
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <atomic>
#include <tusb.h>

namespace UsbKeyboard {
namespace {
USBHIDKeyboard usbKeyboard;
USBHID usbHid;
Keyboard::State usbKeyboardState;
std::atomic<uint32_t> usbSession{0};

void onUsbEvent(void*, esp_event_base_t base, int32_t event, void*) {
  if (base == ARDUINO_USB_EVENTS &&
      (event == ARDUINO_USB_STARTED_EVENT ||
       event == ARDUINO_USB_STOPPED_EVENT ||
       event == ARDUINO_USB_SUSPEND_EVENT ||
       event == ARDUINO_USB_RESUME_EVENT)) {
    // The USB event task only marks a new session. All HID sends stay on
    // the input task, including when disconnect/reconnect occurs between polls.
    usbSession.fetch_add(1, std::memory_order_relaxed);
  }
}

} // namespace

void begin() {
  USB.onEvent(onUsbEvent);
  usbKeyboard.begin();
  USB.begin();
}

void update(uint16_t pressed) {
  const uint32_t session = usbSession.load(std::memory_order_relaxed);
  const bool active = tud_mounted() && !tud_suspended();
  usbKeyboardState.update(pressed, session, active,
      [](const Keyboard::Report& report) {
        // A busy endpoint is retried on the next poll. Bound the transfer wait
        // to 5ms so an unresponsive host cannot stall input for 100ms per key.
        return usbHid.ready() && usbHid.SendReport(
            HID_REPORT_ID_KEYBOARD, &report, sizeof(report), 5);
      });
}

} // namespace UsbKeyboard
