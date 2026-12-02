#include <Arduino.h>
#include <Wire.h>
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"
#include "joybus_decode.h"

namespace {
constexpr gpio_num_t dataPin = GPIO_NUM_7;
constexpr rmt_channel_t txChannel = RMT_CHANNEL_0;
constexpr rmt_channel_t rxChannel = RMT_CHANNEL_4;
RingbufHandle_t frames;
rmt_item32_t pollCommand[9];

bool enablePower() {
  // StickS3 internal I2C: M5PM1 PWR_CFG bit 2 supplies 3V3_L2.
  constexpr uint8_t address = 0x6e;
  if (!Wire.begin(47, 48, 100000)) return false;
  Wire.beginTransmission(address);
  Wire.write(0x06);
  if (Wire.endTransmission(false) || Wire.requestFrom(address, size_t(1)) != 1) return false;
  uint8_t config = Wire.read();
  Wire.beginTransmission(address);
  Wire.write(0x06);
  Wire.write(config | 4);
  return Wire.endTransmission() == 0;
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
  Serial.begin(115200);
  while (!enablePower()) {
    Serial.println("M5PM1 power setup failed");
    delay(1000);
  }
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
  static unsigned good, missing, malformed;
  static uint32_t lastLog;
  static bool validBefore;
  static uint8_t previous[4];
  uint8_t data[4] = {};
  const char *error = readController(data);
  bool valid = !error;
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
    Serial.println();
    lastLog = millis();
  }
  memcpy(previous, data, sizeof(data));
  validBefore = valid;
  delay(10);
}
