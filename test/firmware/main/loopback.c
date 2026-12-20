#include <string.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/i2c_slave.h"
#include "driver/rmt_rx.h"
#include "esp_err.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "loopback.h"
#include "loopback_tcl.h"

#define I2C_PAYLOAD_MAX 64
#define RMT_SYMBOL_COUNT 64

/* The second I2C controller is a slave with a known response. Its ISR
 * copies received bytes into the queue before the driver reuses them. */
typedef struct {
    size_t size;
    uint8_t bytes[I2C_PAYLOAD_MAX];
} received_t;

static i2c_slave_dev_handle_t slave;
static QueueHandle_t received;
static rmt_channel_handle_t rmt;
static QueueHandle_t captured;
static rmt_symbol_word_t symbols[RMT_SYMBOL_COUNT];
static bool rmt_enabled;
static bool capture_pending;
static uint32_t rmt_resolution;

static dgx_tcl_status_t fixture_error(dgx_tcl_call_t *call, esp_err_t err)
{
    return dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
}

static bool receive_i2c(i2c_slave_dev_handle_t dev, const i2c_slave_rx_done_event_data_t *event, void *arg)
{
    received_t data = {.size = event->length};
    if (data.size <= sizeof data.bytes) memcpy(data.bytes, event->buffer, data.size);
    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR(received, &data, &woken);
    return woken == pdTRUE;
}

static void close_i2c(void)
{
    if (slave) {
        i2c_del_slave_device(slave);
        slave = NULL;
    }
    if (received) {
        vQueueDelete(received);
        received = NULL;
    }
}

dgx_tcl_status_t fixture_i2c_open(dgx_tcl_call_t *call, int32_t sda, int32_t scl)
{
    if (slave) return fixture_error(call, ESP_ERR_INVALID_STATE);
    received = xQueueCreate(1, sizeof(received_t));
    if (!received) return fixture_error(call, ESP_ERR_NO_MEM);
    const i2c_slave_config_t config = {
        .i2c_port = 1, .sda_io_num = sda, .scl_io_num = scl, .clk_source = I2C_CLK_SRC_DEFAULT,
        .send_buf_depth = 128, .receive_buf_depth = 128, .slave_addr = 0x42,
        .addr_bit_len = I2C_ADDR_BIT_LEN_7, .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_slave_device(&config, &slave);
    if (err == ESP_OK) {
        const i2c_slave_event_callbacks_t callbacks = {.on_receive = receive_i2c};
        err = i2c_slave_register_event_callbacks(slave, &callbacks, NULL);
    }
    if (err != ESP_OK) {
        close_i2c();
        return fixture_error(call, err);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t fixture_i2c_load(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    if (!slave || !data.len || data.len > I2C_PAYLOAD_MAX) return fixture_error(call, ESP_ERR_INVALID_ARG);
    uint32_t written = 0;
    esp_err_t err = i2c_slave_write(slave, data.data, data.len, &written, 100);
    if (err != ESP_OK) return fixture_error(call, err);
    if (written != data.len) return dgx_tcl_error(call, DGX_TCL_LIT("incomplete slave FIFO write"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t fixture_i2c_received(dgx_tcl_call_t *call)
{
    if (!slave) return fixture_error(call, ESP_ERR_INVALID_STATE);
    received_t data;
    if (xQueueReceive(received, &data, 0) != pdTRUE) return DGX_TCL_OK;
    if (data.size > sizeof data.bytes) return dgx_tcl_error(call, DGX_TCL_LIT("unexpected slave receive size"));
    return dgx_tcl_return_bytes(call, data.bytes, data.size);
}

dgx_tcl_status_t fixture_i2c_close(dgx_tcl_call_t *call)
{
    close_i2c();
    return DGX_TCL_OK;
}

/* Probe the connection with an open-drain output and weak pull-ups. The high,
 * low, high sequence distinguishes a jumper from an unconnected input. */
dgx_tcl_status_t fixture_wire(dgx_tcl_call_t *call, int32_t output, int32_t input)
{
    if (output < 0 || output >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(output) ||
        input < 0 || input >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(input) || input == output)
        return fixture_error(call, ESP_ERR_INVALID_ARG);
    const gpio_config_t config = {
        .pin_bit_mask = (UINT64_C(1) << output) | (UINT64_C(1) << input),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    esp_err_t err = gpio_config(&config);
    if (err == ESP_OK) err = gpio_set_level(output, 1);
    if (err == ESP_OK) err = gpio_set_direction(output, GPIO_MODE_INPUT_OUTPUT_OD);
    esp_rom_delay_us(100);
    bool high = gpio_get_level(input) == 1;
    if (err == ESP_OK) err = gpio_set_level(output, 0);
    esp_rom_delay_us(100);
    bool low = gpio_get_level(input) == 0;
    if (err == ESP_OK) err = gpio_set_level(output, 1);
    esp_rom_delay_us(100);
    high = high && gpio_get_level(input) == 1;
    gpio_reset_pin(output);
    gpio_reset_pin(input);
    return err == ESP_OK ? dgx_tcl_return_bool(call, high && low) : fixture_error(call, err);
}

static bool receive_rmt(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event, void *arg)
{
    const size_t count = event->num_symbols;
    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR(captured, &count, &woken);
    return woken == pdTRUE;
}

static void close_pwm(void)
{
    if (rmt) {
        if (rmt_enabled) rmt_disable(rmt);
        rmt_del_channel(rmt);
        rmt = NULL;
    }
    rmt_enabled = false;
    capture_pending = false;
    rmt_resolution = 0;
    if (captured) {
        vQueueDelete(captured);
        captured = NULL;
    }
}

dgx_tcl_status_t fixture_pwm_open(dgx_tcl_call_t *call, int32_t pin, int32_t resolution)
{
    if (resolution <= 0) return fixture_error(call, ESP_ERR_INVALID_ARG);
    if (rmt) return fixture_error(call, ESP_ERR_INVALID_STATE);
    captured = xQueueCreate(1, sizeof(size_t));
    if (!captured) return fixture_error(call, ESP_ERR_NO_MEM);
    const rmt_rx_channel_config_t config = {
        .gpio_num = pin, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = resolution, .mem_block_symbols = RMT_SYMBOL_COUNT,
    };
    esp_err_t err = rmt_new_rx_channel(&config, &rmt);
    if (err == ESP_OK) {
        const rmt_rx_event_callbacks_t callbacks = {.on_recv_done = receive_rmt};
        err = rmt_rx_register_event_callbacks(rmt, &callbacks, NULL);
    }
    if (err == ESP_OK) {
        err = rmt_enable(rmt);
        rmt_enabled = err == ESP_OK;
    }
    if (err != ESP_OK) {
        close_pwm();
        return fixture_error(call, err);
    }
    rmt_resolution = resolution;
    return DGX_TCL_OK;
}

dgx_tcl_status_t fixture_pwm_start(dgx_tcl_call_t *call, int32_t max_us, int32_t min_ns)
{
    if (!rmt || capture_pending) return fixture_error(call, ESP_ERR_INVALID_STATE);
    if (max_us <= 1 || max_us > 32767 || min_ns <= 0 || min_ns >= max_us * 1000 ||
        (uint64_t)max_us * rmt_resolution / 1000000 > 32767) return fixture_error(call, ESP_ERR_INVALID_ARG);
    const rmt_receive_config_t config = {.signal_range_min_ns = min_ns, .signal_range_max_ns = (uint32_t)max_us * 1000};
    esp_err_t err = rmt_receive(rmt, symbols, sizeof symbols, &config);
    if (err != ESP_OK) return fixture_error(call, err);
    capture_pending = true;
    return DGX_TCL_OK;
}

static int compare_pulses(const void *a, const void *b)
{
    return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b;
}

dgx_tcl_status_t fixture_pwm_result(dgx_tcl_call_t *call)
{
    if (!rmt || !capture_pending) return fixture_error(call, ESP_ERR_INVALID_STATE);
    size_t count;
    if (xQueueReceive(captured, &count, 0) != pdTRUE) return DGX_TCL_OK;
    capture_pending = false;
    if (count < 5 || count > RMT_SYMBOL_COUNT) return dgx_tcl_error(call, DGX_TCL_LIT("not enough PWM pulses"));

    /* Measure the steady-state widths using the median of complete symbols.
     * The start and stop of generation may truncate boundary pulses. */
    uint16_t high[RMT_SYMBOL_COUNT], low[RMT_SYMBOL_COUNT];
    size_t samples = 0;
    for (size_t i = 1; i + 1 < count; ++i) {
        const rmt_symbol_word_t symbol = symbols[i];
        if (!symbol.duration0 || !symbol.duration1 || symbol.level0 == symbol.level1) continue;
        high[samples] = symbol.level0 ? symbol.duration0 : symbol.duration1;
        low[samples] = symbol.level0 ? symbol.duration1 : symbol.duration0;
        samples++;
    }
    if (samples < 3) return dgx_tcl_error(call, DGX_TCL_LIT("not enough complete PWM periods"));
    qsort(high, samples, sizeof *high, compare_pulses);
    qsort(low, samples, sizeof *low, compare_pulses);
    if (dgx_tcl_append_int(call, high[samples / 2]) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, low[samples / 2]);
}

dgx_tcl_status_t fixture_pin_level(dgx_tcl_call_t *call, int32_t pin)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(pin)) return fixture_error(call, ESP_ERR_INVALID_ARG);
    return dgx_tcl_return_int(call, gpio_get_level(pin));
}

/* At 5 MHz, WS2812's short high pulse is one or two ticks, and its long
 * high pulse is four or five ticks. Decode the high pulses in wire order. */
dgx_tcl_status_t fixture_rgb_result(dgx_tcl_call_t *call, int32_t bytes)
{
    if (bytes <= 0 || bytes > RMT_SYMBOL_COUNT / 8) return fixture_error(call, ESP_ERR_INVALID_ARG);
    if (!rmt || !capture_pending || rmt_resolution != 5000000) return fixture_error(call, ESP_ERR_INVALID_STATE);
    size_t count;
    if (xQueueReceive(captured, &count, 0) != pdTRUE) return DGX_TCL_OK;
    capture_pending = false;
    if (count > RMT_SYMBOL_COUNT) return fixture_error(call, ESP_ERR_INVALID_SIZE);
    uint8_t data[RMT_SYMBOL_COUNT / 8] = {0};
    size_t bits = 0;
    for (size_t i = 0; i < count; ++i) {
        const rmt_symbol_word_t symbol = symbols[i];
        const unsigned durations[] = {symbol.duration0, symbol.duration1};
        const bool levels[] = {symbol.level0, symbol.level1};
        for (size_t half = 0; half < 2; ++half) {
            if (!levels[half] || !durations[half]) continue;
            if (bits >= (size_t)bytes * 8 || durations[half] > 6) return dgx_tcl_error(call, DGX_TCL_LIT("unexpected RGB pulse"));
            if (durations[half] >= 3) data[bits / 8] |= 1U << (7 - bits % 8);
            ++bits;
        }
    }
    if (bits != (size_t)bytes * 8) return dgx_tcl_errorf(call, "expected %d RGB bits, got %u", (int)bytes * 8, (unsigned)bits);
    return dgx_tcl_return_bytes(call, data, bytes);
}

dgx_tcl_status_t fixture_pwm_close(dgx_tcl_call_t *call)
{
    close_pwm();
    return DGX_TCL_OK;
}

void loopback_cleanup(void)
{
    close_pwm();
    close_i2c();
}

dgx_tcl_status_t loopback_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &fixture_commands, NULL);
}
