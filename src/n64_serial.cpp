#include <Arduino.h>
#include <M5Unified.h>
#include "web_monitor.h"
#ifdef N64_USB_GAMEPAD
#include <atomic>
#include <USB.h>
#ifdef N64_USB_SWITCH_WIRED
#include "n64_switch_wired.h"
#else
#include <USBHIDGamepad.h>
#endif
#include <tusb.h>
#else
#include "usb_keyboard.h"
#include "ble_keyboard.h"
#endif
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "joybus_decode.h"

namespace {
constexpr gpio_num_t dataPin = GPIO_NUM_7;
constexpr rmt_channel_t txChannel = RMT_CHANNEL_0;
constexpr rmt_channel_t rxChannel = RMT_CHANNEL_4;
RingbufHandle_t frames;
rmt_item32_t pollCommand[9];

M5Canvas canvas(&M5.Display);
bool canvasReady, webReady;

#ifdef N64_USB_GAMEPAD
std::atomic<unsigned> mountCount{0};
unsigned attempts, successes;
void recordMount(void *, esp_event_base_t, int32_t, void *) {
  ++mountCount;
}
#endif

void drawMonitor(unsigned buttons, int x, int y, bool connected) {
  lgfx::LGFXBase &lcd = canvasReady ? static_cast<lgfx::LGFXBase&>(canvas) : M5.Display;
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(lgfx::textdatum::top_left);
#ifdef N64_USB_GAMEPAD
  lcd.setCursor(2,1);
  lcd.printf("USB:%s mounts:%u", tud_suspended() ? "suspend" : tud_mounted() ? "on" : "off", mountCount.load());
#else
  lcd.drawString(webReady ? "N64-Monitor  192.168.4.1" : "N64  Wi-Fi unavailable", 3, 1);
#endif
  struct Key { const char *label; int x, y; };
  static constexpr Key keys[] = {
    {">",52,59},{"<",20,59},{"v",36,75},{"^",36,43},{"START",108,47},{"Z",84,24},
    {"B",168,84},{"A",188,100},{"C>",219,55},{"C<",185,55},{"Cv",202,72},{"C^",202,38},
    {"R",204,20},{"L",36,20}
  };
  lcd.setTextDatum(lgfx::textdatum::middle_center);
  for (unsigned i = 0; i < 14; ++i) {
    const auto &k = keys[i];
    int width = i == 4 ? 38 : 18;
    lcd.fillRoundRect(k.x-width/2,k.y-7,width,14,3,buttons & (1U<<i) ? TFT_DARKGREEN : TFT_DARKGREY);
    lcd.drawString(k.label,k.x,k.y);
  }
  lcd.drawCircle(110,91,22,TFT_LIGHTGREY);
  lcd.drawFastHLine(89,91,43,TFT_DARKGREY);
  lcd.drawFastVLine(110,70,43,TFT_DARKGREY);
  float scale = 22.0f / fmaxf(80.0f,hypotf(x,y));
  if (connected) lcd.fillCircle(110+lroundf(x*scale),91-lroundf(y*scale),3,TFT_GREEN);
  lcd.setTextDatum(lgfx::textdatum::top_left);
  lcd.setCursor(4,119);
#ifdef N64_USB_GAMEPAD
  lcd.printf("Try:%u OK:%u", attempts, successes);
#else
  if (connected) lcd.printf("X %d   Y %d",x,y);
  else lcd.print("Controller: no response");
#endif
  if (canvasReady) canvas.pushSprite(0,0);
}

#ifdef N64_USB_GAMEPAD
#ifdef N64_USB_SWITCH_WIRED
// SwitchWired uses the TinyUSB endpoint directly.
#elif defined(N64_USB_DPAD)
// Same six axes and 32 button bits as TinyUSB's gamepad descriptor.
constexpr uint8_t dpadDescriptor[] = {
  HID_USAGE_PAGE(1), HID_USAGE(5), HID_COLLECTION(HID_COLLECTION_APPLICATION),
  HID_REPORT_ID(HID_REPORT_ID_GAMEPAD)
  HID_USAGE_PAGE(1), HID_USAGE(0x30), HID_USAGE(0x31), HID_USAGE(0x32),
  HID_USAGE(0x35), HID_USAGE(0x33), HID_USAGE(0x34),
  HID_LOGICAL_MIN(0x81), HID_LOGICAL_MAX(0x7f), HID_REPORT_COUNT(6),
  HID_REPORT_SIZE(8), HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
  // N64 direction bits, least significant first: right, left, down, up.
  HID_USAGE_PAGE(1), HID_USAGE(0x92), HID_USAGE(0x93), HID_USAGE(0x91), HID_USAGE(0x90),
  HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1), HID_REPORT_COUNT(4), HID_REPORT_SIZE(1),
  HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
#ifdef N64_USB_AC_HOME
  // Use one formerly constant bit. Home stays released in every report.
  HID_USAGE_PAGE(0x0c), HID_USAGE_N(0x0223, 2), HID_REPORT_COUNT(1),
  HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
  HID_REPORT_COUNT(3), HID_INPUT(HID_CONSTANT),
#else
  HID_REPORT_COUNT(4), HID_INPUT(HID_CONSTANT),
#endif
  HID_USAGE_PAGE(9), HID_USAGE_MIN(1), HID_USAGE_MAX(32),
  HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(1), HID_REPORT_COUNT(32), HID_REPORT_SIZE(1),
  HID_INPUT(HID_DATA | HID_VARIABLE | HID_ABSOLUTE), HID_COLLECTION_END
};
class DpadGamepad : public USBHIDDevice {
  USBHID hid;
public:
  DpadGamepad() { hid.addDevice(this, sizeof(dpadDescriptor)); }
  void begin() { hid.begin(); }
  uint16_t _onGetDescriptor(uint8_t *dst) override {
    memcpy(dst, dpadDescriptor, sizeof(dpadDescriptor));
    return sizeof(dpadDescriptor);
  }
  bool send(int8_t x, int8_t y, unsigned mask) {
    hid_gamepad_report_t report{};
    report.x = x;
    report.y = y;
    report.hat = mask & 0x0f; // This byte now carries four independent inputs.
    report.buttons = mask >> 4;
    return hid.SendReport(HID_REPORT_ID_GAMEPAD, &report, sizeof(report));
  }
};
DpadGamepad gamepad;
#else
USBHIDGamepad gamepad;
#endif
void sendGamepad(unsigned mask, int x, int y) {
#ifdef N64_USB_SWITCH_WIRED
  successes = SwitchWired::completed.load();
#endif
  if (!tud_mounted() || tud_suspended() || !tud_hid_ready()) return;
  ++attempts;
#ifdef N64_USB_SWITCH_WIRED
  SwitchWired::send(mask, x, y);
#elif defined(N64_USB_DPAD)
  if (gamepad.send(std::max(-127, x), -std::max(-127, y), mask)) ++successes;
#else
  int dx = !!(mask & 1) - !!(mask & 2);
  int dy = !!(mask & 4) - !!(mask & 8);
  static constexpr uint8_t hats[3][3] = {
    {HAT_UP_LEFT,HAT_UP,HAT_UP_RIGHT}, {HAT_LEFT,HAT_CENTER,HAT_RIGHT},
    {HAT_DOWN_LEFT,HAT_DOWN,HAT_DOWN_RIGHT}
  };
  // HID Y grows downwards. Its signed range is -127..127.
  if (gamepad.send(std::max(-127, x), -std::max(-127, y), 0,0,0,0,
               hats[dy+1][dx+1], mask >> 4)) ++successes;
#endif
}
#else
int axisDirection(int value, int previous) {
  if (value >= 24) return 1;
  if (value <= -24) return -1;
  if (previous > 0 && value > 16) return 1;
  if (previous < 0 && value < -16) return -1;
  return 0;
}

#endif

void updateOutputs(bool valid, const uint8_t data[4]) {
  static uint8_t failures;
  static bool connected;
  static unsigned buttons;
  static int x,y;
  static uint32_t last;
  if (valid) failures = 0;
  else if (failures < 3) ++failures;
#ifdef N64_USB_GAMEPAD
  if (!valid && failures < 3) return;
#else
  static int horizontal, vertical;
  static uint16_t hidButtons;
  if (!valid && failures < 3) {
    UsbKeyboard::update(hidButtons);
    BleKeyboard::update(hidButtons);
    return;
  }
#endif
  unsigned mask = valid ? data[0] | ((data[1] & 63) << 8) : 0;
  int sx = valid ? (int8_t)data[2] : 0, sy = valid ? (int8_t)data[3] : 0;
#ifdef N64_USB_GAMEPAD
  sendGamepad(mask,sx,sy);
#else
  horizontal = axisDirection(sx,horizontal);
  vertical = axisDirection(sy,vertical);
  hidButtons = mask;
  if (horizontal > 0) hidButtons |= 1;
  if (horizontal < 0) hidButtons |= 2;
  if (vertical < 0) hidButtons |= 4;
  if (vertical > 0) hidButtons |= 8;
  UsbKeyboard::update(hidButtons);
  BleKeyboard::update(hidButtons);
#endif
  if (valid == connected && mask == buttons &&
      ((sx == x && sy == y) || millis()-last < 33)) {
#ifdef N64_USB_GAMEPAD
    if (millis()-last >= 250) {
      drawMonitor(mask,sx,sy,valid);
      last = millis();
    }
#endif
    return;
  }
  connected = valid;
  buttons = mask;
  x = sx;
  y = sy;
  last = millis();
  WebMonitor::publish(mask,x,y,connected);
  drawMonitor(mask,x,y,connected);
}

const char *readController(uint8_t data[4]) {
  ESP_ERROR_CHECK(rmt_rx_start(rxChannel, true));
  ESP_ERROR_CHECK(rmt_write_items(txChannel, pollCommand, 9, true));
  size_t bytes = 0;
  auto *items = static_cast<rmt_item32_t *>(xRingbufferReceive(frames, &bytes, pdMS_TO_TICKS(10)));
  ESP_ERROR_CHECK(rmt_rx_stop(rxChannel));
  if (!items) return "timeout";
  const char *error = joybus_decode(items, bytes / sizeof(*items), data);
  vRingbufferReturnItem(frames, items);
  return error;
}
}

void setup() {
#ifdef N64_USB_GAMEPAD
  USB.onEvent(ARDUINO_USB_STARTED_EVENT, recordMount);
#if ARDUINO_USB_CDC_ON_BOOT
  USB.productName("N64 Joybus Gamepad");
#endif
#ifdef N64_USB_CLASS_PER_INTERFACE
  USB.usbClass(0);
  USB.usbSubClass(0);
  USB.usbProtocol(0);
#endif
#ifdef N64_USB_SWITCH_WIRED
  SwitchWired::begin("N64 Switch Wired");
#else
  gamepad.begin();
#endif
  USB.begin();
#else
  UsbKeyboard::begin();
#endif
  Serial.begin(115200);
  auto config = M5.config();
  config.output_power = false;
  config.internal_mic = config.internal_spk = false;
  M5.begin(config);
  M5.Power.M5pm1.setLDOOutput(true);
  M5.Display.setRotation(1);
  canvas.setColorDepth(16);
  canvasReady = canvas.createSprite(240,135) != nullptr;
  webReady = WebMonitor::begin(0);
#ifndef N64_USB_GAMEPAD
  BleKeyboard::begin(M5.Power.getBatteryLevel());
#endif
  drawMonitor(0,0,0,false);
  Serial.printf("LCD %dx%d, Wi-Fi %s\n",M5.Display.width(),M5.Display.height(),webReady ? "N64-Monitor" : "failed");
  rmt_config_t tx = RMT_DEFAULT_CONFIG_TX(dataPin, txChannel);
  tx.clk_div = 8; // 10 MHz, identical pulse units to the IDF probe.
  tx.tx_config.idle_level = RMT_IDLE_LEVEL_HIGH;
  rmt_config_t rx = RMT_DEFAULT_CONFIG_RX(dataPin, rxChannel);
  rx.clk_div = 8;
  rx.rx_config.filter_ticks_thresh = 1; // Preserve the short Joybus pulses.
  rx.rx_config.idle_threshold = 150;
  ESP_ERROR_CHECK(rmt_config(&rx));
  ESP_ERROR_CHECK(rmt_config(&tx));
  ESP_ERROR_CHECK(gpio_set_direction(dataPin, GPIO_MODE_INPUT_OUTPUT_OD));
  esp_rom_gpio_connect_out_signal(dataPin, RMT_SIG_OUT0_IDX, false, false);
  esp_rom_gpio_connect_in_signal(dataPin, RMT_SIG_IN0_IDX, false);
  ESP_ERROR_CHECK(gpio_pullup_en(dataPin));
  ESP_ERROR_CHECK(rmt_driver_install(rxChannel, 1024, 0));
  ESP_ERROR_CHECK(rmt_driver_install(txChannel, 0, 0));
  ESP_ERROR_CHECK(rmt_get_ringbuf_handle(rxChannel, &frames));
  for (int i = 0; i < 9; ++i) {
    bool one = i >= 7; // 0x01 followed by the host stop bit.
    pollCommand[i].duration0 = one ? 10 : 30;
    pollCommand[i].level1 = 1;
    pollCommand[i].duration1 = one ? 30 : 10;
  }
}

void loop() {
  M5.update();
#ifndef N64_USB_GAMEPAD
  static bool resetHandled;
  if (!M5.BtnB.isPressed()) resetHandled = false;
  if (!resetHandled && M5.BtnB.pressedFor(3000)) {
    BleKeyboard::forgetPairing();
    resetHandled = true;
  }
  static uint32_t batteryTime;
  if (millis() - batteryTime >= 60000) {
    BleKeyboard::setBatteryLevel(M5.Power.getBatteryLevel());
    batteryTime = millis();
  }
#endif
  static unsigned good, missing, malformed;
  static uint32_t lastLog;
  static bool validBefore;
  static uint8_t previous[4];
  uint8_t data[4] = {};
  const char *error = readController(data);
  bool valid = !error;
  updateOutputs(valid, data);
  if (valid) ++good;
  else if (!strcmp(error,"no_reply") || !strcmp(error,"timeout")) ++missing;
  else ++malformed;
  if (valid != validBefore || (valid && memcmp(data, previous, 4)) || millis() - lastLog >= 1000) {
    Serial.printf("Arduino N64 %s good=%u missing=%u malformed=%u", valid ? "OK" : error, good, missing, malformed);
    if (valid) {
      const char *names[] = {"D-right","D-left","D-down","D-up","START","Z","B","A",
                             "C-right","C-left","C-down","C-up","R","L"};
      unsigned buttons = data[0] | ((data[1] & 0x3f) << 8);
      Serial.printf(" raw=%02x%02x%02x%02x X=%d Y=%d buttons=", data[0], data[1], data[2], data[3], (int8_t)data[2], (int8_t)data[3]);
      if (!buttons) Serial.print("none");
      for (int i = 0; i < 14; ++i)
        if (buttons & (1U << i)) Serial.printf(" %s", names[i]);
    }
#ifdef N64_USB_GAMEPAD
    Serial.printf(" mounts=%u try=%u ok=%u\n", mountCount.load(), attempts, successes);
#else
    Serial.printf(" BLE=%s\n",BleKeyboard::statusText(BleKeyboard::status()));
#endif
    lastLog = millis();
  }
  memcpy(previous, data, sizeof(data));
  validBefore = valid;
  delay(10);
}
