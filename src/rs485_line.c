#include "driver/gpio.h"
#include "rs485_line.h"

static bool output_pin(int32_t pin) {return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);}

esp_err_t extra_rs485_open(int32_t port, int32_t tx, int32_t rx, int32_t rts, int32_t baud, int32_t bits,
    uart_parity_t parity, uart_stop_bits_t stop, int32_t rx_buffer, int32_t tx_buffer, bool invert_rts)
{
    if (port < 0 || port >= UART_NUM_MAX || !output_pin(tx) || !output_pin(rts) || rx < 0 || rx >= GPIO_NUM_MAX ||
        !GPIO_IS_VALID_GPIO(rx) || tx == rx || tx == rts || rx == rts || baud <= 0 || bits < 5 || bits > 8 ||
        rx_buffer <= UART_HW_FIFO_LEN(port) || tx_buffer <= UART_HW_FIFO_LEN(port)) return ESP_ERR_INVALID_ARG;
    if (uart_is_driver_installed(port)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = uart_driver_install(port, rx_buffer, tx_buffer, 0, NULL, 0);
    if (err != ESP_OK) return err;
    const uart_config_t config = {.baud_rate = baud, .data_bits = (uart_word_length_t)(bits - 5),
        .parity = parity, .stop_bits = stop, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    err = uart_param_config(port, &config);
    if (err == ESP_OK) err = uart_set_rx_full_threshold(port, UART_HW_FIFO_LEN(port) / 2);
    if (err == ESP_OK) err = uart_set_pin(port, tx, rx, rts, UART_PIN_NO_CHANGE);
    if (err == ESP_OK) err = uart_set_mode(port, UART_MODE_RS485_HALF_DUPLEX);
    if (err == ESP_OK && invert_rts) err = uart_set_line_inverse(port, UART_SIGNAL_RTS_INV);
    if (err != ESP_OK) uart_driver_delete(port);
    return err;
}
