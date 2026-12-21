#pragma once

#include <stdbool.h>
#include "driver/uart.h"
#include "esp_err.h"

/* Installs the UART driver in RS-485 half-duplex mode, with RTS driving the
 * transceiver direction. The hardware drops the echo of transmitted bytes.
 * On failure the driver is not left installed. */
esp_err_t extra_rs485_open(int32_t port, int32_t tx, int32_t rx, int32_t rts, int32_t baud, int32_t bits,
    uart_parity_t parity, uart_stop_bits_t stop, int32_t rx_buffer, int32_t tx_buffer, bool invert_rts);
