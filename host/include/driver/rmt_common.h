#pragma once
/* driver/rmt_common.h of ESP-IDF for its linux target; see rmt_tx.h and rmt_rx.h beside it. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { RMT_CLK_SRC_DEFAULT } rmt_clock_source_t;
typedef struct rmt_linux_channel *rmt_channel_handle_t;

typedef union {
    struct {
        uint16_t duration0 : 15;
        uint16_t level0 : 1;
        uint16_t duration1 : 15;
        uint16_t level1 : 1;
    };
    uint32_t val;
} rmt_symbol_word_t;

esp_err_t rmt_enable(rmt_channel_handle_t channel);
esp_err_t rmt_disable(rmt_channel_handle_t channel);
esp_err_t rmt_del_channel(rmt_channel_handle_t channel);

#ifdef __cplusplus
}
#endif
