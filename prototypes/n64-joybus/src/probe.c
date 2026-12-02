#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "driver/i2c_master.h"
#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define DATA_PIN 7
#define CLOCK_HZ 10000000

static void enable_controller_power(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t pm;
    i2c_master_bus_config_t config = {
        .i2c_port = 0, .sda_io_num = 47, .scl_io_num = 48,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&config, &bus));
    i2c_device_config_t device = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x6e,
        .scl_speed_hz = 100000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &device, &pm));
    // M5PM1 PWR_CFG bit 2 enables the 3V3_L2 supply.
    uint8_t command[] = {0x06, 0};
    ESP_ERROR_CHECK(i2c_master_transmit_receive(pm, command, 1, command + 1, 1, 100));
    command[1] |= 1U << 2;
    ESP_ERROR_CHECK(i2c_master_transmit(pm, command, sizeof(command), 100));
}

static bool received(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event,
                     void *context)
{
    BaseType_t wake = pdFALSE;
    xQueueSendFromISR((QueueHandle_t)context, &event->num_symbols, &wake);
    return wake == pdTRUE;
}

static const char *decode(const rmt_symbol_word_t *symbols, size_t count, uint8_t data[4])
{
    // The receiver can start on an idle-high half-symbol. Count low pulses
    // so that the idle prefix and the driver's EOF marker do not shift bits.
    size_t pulses = 0;
    for (size_t i = 0; i < count; ++i) {
        for (int half = 0; half < 2; ++half) {
            unsigned duration = half ? symbols[i].duration1 : symbols[i].duration0;
            bool high = half ? symbols[i].level1 : symbols[i].level0;
            if (duration == 0 || high) continue;
            bool one = duration < 20;
            if (duration < 4 || duration > 40) return "waveform";
            if (pulses < 8 && one != (pulses == 7)) return "echo";
            if (pulses >= 9 && pulses < 41) {
                size_t byte = (pulses - 9) / 8;
                data[byte] = (data[byte] << 1) | one;
            }
            ++pulses;
        }
    }
    if (pulses <= 9) return "no_reply";
    return pulses == 42 ? NULL : "length";
}

void app_main(void)
{
    enable_controller_power();
    QueueHandle_t done = xQueueCreate(1, sizeof(size_t));
    ESP_ERROR_CHECK(done ? ESP_OK : ESP_ERR_NO_MEM);
    rmt_channel_handle_t rx, tx;
    rmt_rx_channel_config_t rc = {
        .gpio_num = DATA_PIN, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = CLOCK_HZ,
        .mem_block_symbols = 48, .flags.io_loop_back = true,
    };
    ESP_ERROR_CHECK(rmt_new_rx_channel(&rc, &rx));
    rmt_tx_channel_config_t tc = {
        .gpio_num = DATA_PIN, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = CLOCK_HZ,
        .mem_block_symbols = 48, .trans_queue_depth = 1,
        .flags = {.io_loop_back = true, .io_od_mode = true},
    };
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tc, &tx));
    rmt_encoder_handle_t encoder;
    rmt_copy_encoder_config_t ec = {};
    ESP_ERROR_CHECK(rmt_new_copy_encoder(&ec, &encoder));
    rmt_rx_event_callbacks_t callbacks = {.on_recv_done = received};
    ESP_ERROR_CHECK(rmt_rx_register_event_callbacks(rx, &callbacks, done));
    ESP_ERROR_CHECK(rmt_enable(rx));
    ESP_ERROR_CHECK(rmt_enable(tx));
    rmt_symbol_word_t poll[9];
    for (int i = 0; i < 9; ++i) {
        bool one = i >= 7; // 0x01 MSB first, followed by the host stop pulse.
        poll[i] = (rmt_symbol_word_t){.level0 = 0, .duration0 = one ? 10 : 30,
                                       .level1 = 1, .duration1 = one ? 30 : 10};
    }
    rmt_receive_config_t capture = {.signal_range_min_ns = 200, .signal_range_max_ns = 15000};
    rmt_transmit_config_t send = {.flags.eot_level = 1};
    const char *names[] = {"D-right","D-left","D-down","D-up","START","Z","B","A",
                           "C-right","C-left","C-down","C-up","R","L"};
    unsigned good = 0, missing = 0, malformed = 0;
    uint8_t previous[4] = {};
    bool connected = false;
    TickType_t last_log = xTaskGetTickCount();
    for (;;) {
        rmt_symbol_word_t raw[64];
        size_t count = 0;
        uint8_t data[4] = {};
        ESP_ERROR_CHECK(rmt_receive(rx, raw, sizeof(raw), &capture));
        ESP_ERROR_CHECK(rmt_transmit(tx, encoder, poll, sizeof(poll), &send));
        ESP_ERROR_CHECK(rmt_tx_wait_all_done(tx, 10));
        const char *error;
        if (xQueueReceive(done, &count, pdMS_TO_TICKS(10))) {
            error = decode(raw, count, data);
        } else {
            error = "timeout";
            ESP_ERROR_CHECK(rmt_disable(rx));
            xQueueReset(done);
            ESP_ERROR_CHECK(rmt_enable(rx));
        }
        if (!error) ++good;
        else if (!strcmp(error, "no_reply") || !strcmp(error, "timeout")) ++missing;
        else ++malformed;
        TickType_t now = xTaskGetTickCount();
        bool valid = error == NULL;
        if (connected != valid || (valid && memcmp(previous, data, 4)) ||
            now - last_log >= pdMS_TO_TICKS(1000)) {
            printf("%s symbols=%u good=%u missing=%u malformed=%u",
                   valid ? "N64" : error, (unsigned)count, good, missing, malformed);
            if (valid) {
                printf(" raw=%02x%02x%02x%02x X=%d Y=%d buttons=", data[0], data[1],
                       data[2], data[3], (int8_t)data[2], (int8_t)data[3]);
                unsigned buttons = data[0] | ((data[1] & 0x3f) << 8);
                if (!buttons) printf("none");
                for (int i = 0; i < 14; ++i)
                    if (buttons & (1U << i)) printf(" %s", names[i]);
            }
            puts("");
            last_log = now;
        }
        memcpy(previous, data, sizeof(data));
        connected = valid;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
