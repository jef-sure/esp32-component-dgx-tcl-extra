#pragma once
/*
 * driver/twai.h of ESP-IDF for its linux target, as far as this component uses it: a controller alone on its bus. Nobody
 * acknowledges what it sends, so in the normal mode the first frame is sent again and again and the rest wait behind it;
 * nothing is ever received.
 */
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { TWAI_MODE_NORMAL, TWAI_MODE_NO_ACK, TWAI_MODE_LISTEN_ONLY } twai_mode_t;
typedef enum { TWAI_STATE_STOPPED, TWAI_STATE_RUNNING, TWAI_STATE_BUS_OFF, TWAI_STATE_RECOVERING } twai_state_t;
typedef struct twai_linux *twai_handle_t;

typedef struct {
    uint32_t extd : 1;
    uint32_t rtr : 1;
    uint32_t identifier;
    uint8_t data_length_code;
    uint8_t data[8];
} twai_message_t;

typedef struct {
    int controller_id;
    twai_mode_t mode;
    gpio_num_t tx_io, rx_io;
    uint32_t tx_queue_len, rx_queue_len;
} twai_general_config_t;

typedef struct {
    uint32_t bitrate;
} twai_timing_config_t;

typedef struct {
    uint32_t acceptance_mask;
} twai_filter_config_t;

typedef struct {
    twai_state_t state;
    uint32_t msgs_to_tx, msgs_to_rx;
    uint32_t tx_error_counter, rx_error_counter;
} twai_status_info_t;

#define TWAI_GENERAL_CONFIG_DEFAULT_V2(controller, tx, rx, mode_) \
    {.controller_id = (controller), .mode = (mode_), .tx_io = (tx), .rx_io = (rx), .tx_queue_len = 5, .rx_queue_len = 5}
#define TWAI_TIMING_CONFIG_50KBITS() {50000}
#define TWAI_TIMING_CONFIG_100KBITS() {100000}
#define TWAI_TIMING_CONFIG_125KBITS() {125000}
#define TWAI_TIMING_CONFIG_250KBITS() {250000}
#define TWAI_TIMING_CONFIG_500KBITS() {500000}
#define TWAI_TIMING_CONFIG_1MBITS() {1000000}
#define TWAI_FILTER_CONFIG_ACCEPT_ALL() {0xffffffff}

esp_err_t twai_driver_install_v2(const twai_general_config_t *general, const twai_timing_config_t *timing,
    const twai_filter_config_t *filter, twai_handle_t *bus);
esp_err_t twai_driver_uninstall_v2(twai_handle_t bus);
esp_err_t twai_start_v2(twai_handle_t bus);
esp_err_t twai_stop_v2(twai_handle_t bus);
esp_err_t twai_transmit_v2(twai_handle_t bus, const twai_message_t *message, TickType_t ticks);
esp_err_t twai_receive_v2(twai_handle_t bus, twai_message_t *message, TickType_t ticks);
esp_err_t twai_initiate_recovery_v2(twai_handle_t bus);
esp_err_t twai_get_status_info_v2(twai_handle_t bus, twai_status_info_t *status);

#ifdef __cplusplus
}
#endif
