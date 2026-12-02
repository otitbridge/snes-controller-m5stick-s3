#include <Arduino.h>
#include <M5Unified.h>
#include "web_monitor.h"
#ifdef N64_USB_GAMEPAD
#include <USB.h>
#include <USBHIDGamepad.h>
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

void drawMonitor(unsigned buttons, int x, int y, bool connected) {
  lgfx::LGFXBase &lcd = canvasReady ? static_cast<lgfx::LGFXBase&>(canvas) : M5.Display;
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(lgfx::textdatum::top_left);
  lcd.drawString(webReady ? "N64-Monitor  192.168.4.1" : "N64  Wi-Fi unavailable", 3, 1);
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
  if (connected) lcd.printf("X %d   Y %d",x,y);
  else lcd.print("Controller: no response");
  if (canvasReady) canvas.pushSprite(0,0);
}

#ifdef N64_USB_GAMEPAD
USBHIDGamepad gamepad;
void sendGamepad(unsigned mask, int x, int y) {
  if (!tud_mounted() || tud_suspended() || !tud_hid_ready()) return;
  int dx = !!(mask & 1) - !!(mask & 2);
  int dy = !!(mask & 4) - !!(mask & 8);
  static constexpr uint8_t hats[3][3] = {
    {HAT_UP_LEFT,HAT_UP,HAT_UP_RIGHT}, {HAT_LEFT,HAT_CENTER,HAT_RIGHT},
    {HAT_DOWN_LEFT,HAT_DOWN,HAT_DOWN_RIGHT}
  };
  // HID Y grows downwards. Its signed range is -127..127.
  gamepad.send(std::max(-127, x), -std::max(-127, y), 0,0,0,0,
               hats[dy+1][dx+1], mask >> 4);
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
      ((sx == x && sy == y) || millis()-last < 33)) return;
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
  USB.productName("N64 Joybus Gamepad");
  gamepad.begin();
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
    Serial.println();
#else
    Serial.printf(" BLE=%s\n",BleKeyboard::statusText(BleKeyboard::status()));
#endif
    lastLog = millis();
  }
  memcpy(previous, data, sizeof(data));
  validBefore = valid;
  delay(10);
}
