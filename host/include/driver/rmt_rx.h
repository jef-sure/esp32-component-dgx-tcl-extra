#pragma once
/*
 * driver/rmt_rx.h of ESP-IDF for its linux target, as far as this component uses it: a pin on which no pulse ever comes,
 * so a reception never ends by itself.
 */
#include "driver/rmt_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SOC_RMT_SUPPORT_RX_PINGPONG 1
#define SOC_RMT_MEM_WORDS_PER_CHANNEL 48

typedef struct {
    gpio_num_t gpio_num;
    rmt_clock_source_t clk_src;
    uint32_t resolution_hz;
    size_t mem_block_symbols;
    struct {
        uint32_t invert_in : 1;
    } flags;
} rmt_rx_channel_config_t;

typedef struct {
    uint32_t signal_range_min_ns;
    uint32_t signal_range_max_ns;
} rmt_receive_config_t;

typedef struct {
    rmt_symbol_word_t *received_symbols;
    size_t num_symbols;
} rmt_rx_done_event_data_t;

typedef bool (*rmt_rx_done_callback_t)(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event, void *context);

typedef struct {
    rmt_rx_done_callback_t on_recv_done;
} rmt_rx_event_callbacks_t;

esp_err_t rmt_new_rx_channel(const rmt_rx_channel_config_t *config, rmt_channel_handle_t *channel);
esp_err_t rmt_rx_register_event_callbacks(rmt_channel_handle_t channel, const rmt_rx_event_callbacks_t *callbacks, void *context);
esp_err_t rmt_receive(rmt_channel_handle_t channel, void *buffer, size_t size, const rmt_receive_config_t *config);

#ifdef __cplusplus
}
#endif
