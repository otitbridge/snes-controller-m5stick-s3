#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef ESP_PLATFORM
#include "esp_idf_version.h"
#if ESP_IDF_VERSION_MAJOR >= 5
#include "driver/rmt_types.h"
typedef rmt_symbol_word_t joybus_symbol_t;
#else
#include "driver/rmt.h"
typedef rmt_item32_t joybus_symbol_t;
#endif
#else
// Field representation for decoding synthetic RMT captures on the host.
typedef struct { uint16_t duration0, level0, duration1, level1; } joybus_symbol_t;
#endif

static inline const char *joybus_decode(const joybus_symbol_t *symbols, size_t count, uint8_t data[4])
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
