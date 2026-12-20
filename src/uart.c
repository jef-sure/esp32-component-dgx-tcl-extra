#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "extra_uart_tcl.h"

struct extra_uart {
    uart_port_t port;
    dgx_tcl_t *tcl;
    QueueHandle_t events;
    SemaphoreHandle_t stopped;
    atomic_bool stopping;
    unsigned refs;
    bool reading;
    bool writing;
};

typedef struct {
    dgx_tcl_uart_t *owner;
    int64_t deadline;
    size_t transferred;
    uint8_t data[];
} uart_io_t;

/* The UART driver's event queue is read by this task only when explicitly
 * requested. Tcl receives a notification and reads the bytes itself. */
static void uart_event_task(void *arg)
{
    dgx_tcl_uart_t *uart = arg;
    uart_event_t event;
    while (xQueueReceive(uart->events, &event, portMAX_DELAY) == pdTRUE) {
        if (atomic_load(&uart->stopping)) break;
        if (event.type == UART_DATA) {
            size_t available;
            if (uart_get_buffered_data_len(uart->port, &available) != ESP_OK || !available) continue;
            char count[24];
            int n = snprintf(count, sizeof count, "%u", (unsigned)available);
            const char *texts[] = {count};
            const size_t lengths[] = {(size_t)n};
            dgx_tcl_method_post(uart->tcl, uart, "on_data", texts, lengths, 1);
        }
    }
    xSemaphoreGive(uart->stopped);
    vTaskDelete(NULL);
}

static void release_uart(dgx_tcl_uart_t *uart)
{
    if (--uart->refs) return;
    if (uart->stopped) {
        atomic_store(&uart->stopping, true);
        uart_event_t wake = {0};
        /* A full queue already guarantees that the receiver can wake. */
        xQueueSend(uart->events, &wake, 0);
        xSemaphoreTake(uart->stopped, portMAX_DELAY);
        vSemaphoreDelete(uart->stopped);
    }
    uart_driver_delete(uart->port);
    free(uart);
}

void dgx_tcl_uart_free(dgx_tcl_uart_t *uart)
{
    release_uart(uart);
}

dgx_tcl_status_t dgx_tcl_uart_uart_new(dgx_tcl_call_t *call, int32_t port, int32_t tx, int32_t rx, int32_t baud, int32_t bits,
                                     dgx_tcl_uart_parity_t parity, dgx_tcl_uart_stop_t stop, int32_t rx_buffer, bool notify)
{
    if (port < 0 || port >= UART_NUM_MAX || baud <= 0 || bits < 5 || bits > 8 || rx_buffer <= UART_HW_FIFO_LEN(port) ||
        (tx != -1 && (tx < 0 || tx >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(tx))) ||
        (rx != -1 && (rx < 0 || rx >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(rx))) || (tx == -1 && rx == -1) ||
        (tx >= 0 && tx == rx)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (uart_is_driver_installed(port)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (notify && !call->tcl->config.ring) return dgx_tcl_error(call, DGX_TCL_LIT("UART notifications need a Tcl message ring"));
    dgx_tcl_uart_t *uart = calloc(1, sizeof *uart);
    if (!uart) return extra_error(call, ESP_ERR_NO_MEM);
    uart->port = port;
    uart->tcl = call->tcl;
    uart->refs = 1;
    atomic_init(&uart->stopping, false);
    /* The FIFO is used directly for TX so writes can suspend the script
     * without waiting in uart_write_bytes(). */
    esp_err_t err = uart_driver_install(port, rx_buffer, 0, notify ? 16 : 0, notify ? &uart->events : NULL, 0);
    if (err != ESP_OK) {
        free(uart);
        return extra_error(call, err);
    }
    const uart_config_t config = {
        .baud_rate = baud, .data_bits = (uart_word_length_t)(bits - 5),
        .parity = parity == DGX_TCL_UART_PARITY_EVEN ? UART_PARITY_EVEN : parity == DGX_TCL_UART_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_DISABLE,
        .stop_bits = stop == DGX_TCL_UART_STOP_TWO ? UART_STOP_BITS_2 : UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT,
    };
    err = uart_param_config(port, &config);
    /* Leave FIFO headroom for interrupt latency at high baud rates. */
    if (err == ESP_OK) err = uart_set_rx_full_threshold(port, UART_HW_FIFO_LEN(port) / 2);
    if (err == ESP_OK) err = uart_set_pin(port, tx, rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err == ESP_OK && notify) {
        uart->stopped = xSemaphoreCreateBinary();
        if (!uart->stopped) err = ESP_ERR_NO_MEM;
        else if (xTaskCreate(uart_event_task, "tcl_uart", 4096, uart, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
            vSemaphoreDelete(uart->stopped);
            uart->stopped = NULL;
            err = ESP_ERR_NO_MEM;
        }
    }
    if (err != ESP_OK) {
        dgx_tcl_uart_free(uart);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, uart);
}

dgx_tcl_status_t dgx_tcl_uart_uart_available(dgx_tcl_call_t *call, dgx_tcl_uart_t *self)
{
    size_t count;
    esp_err_t err = uart_get_buffered_data_len(self->port, &count);
    return err == ESP_OK ? dgx_tcl_return_int(call, count) : extra_error(call, err);
}

static uart_io_t *start_io(dgx_tcl_call_t *call, dgx_tcl_uart_t *uart, int32_t timeout, size_t size)
{
    if (size > SIZE_MAX - sizeof(uart_io_t)) return NULL;
    uart_io_t *io = calloc(1, sizeof *io + size);
    if (!io) return NULL;
    io->owner = uart;
    uart->refs++;
    io->deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
    call->state = (uintptr_t)io;
    return io;
}

static void finish_io(dgx_tcl_call_t *call, bool read)
{
    uart_io_t *io = (uart_io_t *)call->state;
    if (!io) return;
    dgx_tcl_uart_t *uart = io->owner;
    if (read) uart->reading = false;
    else uart->writing = false;
    free(io);
    call->state = 0;
    release_uart(uart);
}

dgx_tcl_status_t dgx_tcl_uart_uart_read(dgx_tcl_call_t *call, dgx_tcl_uart_t *self, int32_t count, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        finish_io(call, true);
        return DGX_TCL_OK;
    }
    if (!self) {
        finish_io(call, true);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (count < 0 || timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!count) return dgx_tcl_return_bytes(call, NULL, 0);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("UART reads with a timeout require a script that can wait"));
        if (self->reading) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (!start_io(call, self, timeout, count)) return extra_error(call, ESP_ERR_NO_MEM);
        self->reading = true;
    }
    uart_io_t *io = (uart_io_t *)call->state;
    int n = uart_read_bytes(self->port, io->data + io->transferred, count - io->transferred, 0);
    if (n < 0) {
        finish_io(call, true);
        return extra_error(call, ESP_FAIL);
    }
    io->transferred += n;
    if (io->transferred < (size_t)count && esp_timer_get_time() < io->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = dgx_tcl_return_bytes(call, io->data, io->transferred);
    finish_io(call, true);
    return status;
}

dgx_tcl_status_t dgx_tcl_uart_uart_write(dgx_tcl_call_t *call, dgx_tcl_uart_t *self, dgx_tcl_bytes_t data, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        finish_io(call, false);
        return DGX_TCL_OK;
    }
    if (!self) {
        finish_io(call, false);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1 || data.len > INT32_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!data.len) return dgx_tcl_return_int(call, 0);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("UART writes with a timeout require a script that can wait"));
        if (self->writing) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (!start_io(call, self, timeout, 0)) return extra_error(call, ESP_ERR_NO_MEM);
        self->writing = true;
    }
    uart_io_t *io = (uart_io_t *)call->state;
    int n = uart_tx_chars(self->port, (const char *)data.data + io->transferred, data.len - io->transferred);
    if (n < 0) {
        finish_io(call, false);
        return extra_error(call, ESP_FAIL);
    }
    io->transferred += n;
    if (io->transferred < data.len && esp_timer_get_time() < io->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = dgx_tcl_return_int(call, io->transferred);
    finish_io(call, false);
    return status;
}

dgx_tcl_status_t dgx_tcl_uart_uart_flush(dgx_tcl_call_t *call, dgx_tcl_uart_t *self)
{
    if (self->reading) return extra_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = uart_flush_input(self->port);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_uart_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_uart_commands, NULL);
}
