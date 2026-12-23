#pragma once
/*
 * driver/uart.h of ESP-IDF for its linux target, which has no UART driver: as far as this component uses it, over a
 * serial port of the computer. The environment variable DGX_UART<n> names the port of UART n, for example
 * DGX_UART1=/dev/ttyUSB0, or a pseudo-terminal of a program that plays the device. The pins are checked and go nowhere.
 *
 * As on a board, the UART does not tell whether anything is connected: without the variable, and after the port has
 * gone, what is sent is lost and nothing is received. A port that is named and does not open is an error of
 * uart_driver_install().
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef GPIO_NUM_MAX
#define GPIO_NUM_MAX 64
#endif

typedef int uart_port_t;
#define UART_NUM_MAX 6 /* as many as the chip that has the most */
#define UART_HW_FIFO_LEN(port) 128
#define UART_PIN_NO_CHANGE (-1)

typedef enum { UART_DATA_5_BITS, UART_DATA_6_BITS, UART_DATA_7_BITS, UART_DATA_8_BITS } uart_word_length_t;
typedef enum { UART_STOP_BITS_1 = 1, UART_STOP_BITS_2 = 3 } uart_stop_bits_t;
typedef enum { UART_PARITY_DISABLE = 0, UART_PARITY_EVEN = 2, UART_PARITY_ODD = 3 } uart_parity_t;
typedef enum { UART_HW_FLOWCTRL_DISABLE } uart_hw_flowcontrol_t;
typedef enum { UART_SCLK_DEFAULT } uart_sclk_t;
typedef enum { UART_MODE_UART, UART_MODE_RS485_HALF_DUPLEX } uart_mode_t;
typedef enum { UART_SIGNAL_INV_DISABLE = 0, UART_SIGNAL_RTS_INV = 1 } uart_signal_inv_t;
typedef enum { UART_DATA } uart_event_type_t;

typedef struct {
    uart_event_type_t type;
    size_t size;
    bool timeout_flag;
} uart_event_t;

typedef struct {
    int baud_rate;
    uart_word_length_t data_bits;
    uart_parity_t parity;
    uart_stop_bits_t stop_bits;
    uart_hw_flowcontrol_t flow_ctrl;
    uart_sclk_t source_clk;
} uart_config_t;

esp_err_t uart_driver_install(uart_port_t port, int rx_buffer_size, int tx_buffer_size, int queue_size, QueueHandle_t *queue, int intr_alloc_flags);
esp_err_t uart_driver_delete(uart_port_t port);
bool uart_is_driver_installed(uart_port_t port);
esp_err_t uart_param_config(uart_port_t port, const uart_config_t *config);
esp_err_t uart_set_pin(uart_port_t port, int tx, int rx, int rts, int cts);
/* The adapter switches the direction of an RS-485 line, not the program. */
esp_err_t uart_set_mode(uart_port_t port, uart_mode_t mode);
esp_err_t uart_set_line_inverse(uart_port_t port, uint32_t inverse_mask);
esp_err_t uart_set_rx_full_threshold(uart_port_t port, int threshold);
esp_err_t uart_set_rx_timeout(uart_port_t port, uint8_t symbols);
esp_err_t uart_get_buffered_data_len(uart_port_t port, size_t *size);
esp_err_t uart_flush_input(uart_port_t port);
/* Takes the bytes that are there; the component always waits by itself, with ticks of 0. */
int uart_read_bytes(uart_port_t port, void *data, uint32_t length, TickType_t ticks);
int uart_tx_chars(uart_port_t port, const char *data, uint32_t length);
int uart_write_bytes(uart_port_t port, const void *data, size_t size);
esp_err_t uart_wait_tx_done(uart_port_t port, TickType_t ticks);

#ifdef __cplusplus
}
#endif
