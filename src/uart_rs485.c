#include <stdlib.h>
#include "driver/uart.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "io.h"
#include "rs485_line.h"
#include "extra_uart_rs485_tcl.h"

struct dgx_tcl_uart_rs485 {
    uart_port_t port;
    extra_io_worker_t *worker;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool closing;
};

static void release_serial(dgx_tcl_uart_rs485_t *serial)
{
    if (atomic_fetch_sub(&serial->refs, 1) != 1) return;
    uart_driver_delete(serial->port);
    if (serial->worker) extra_io_release(serial->worker);
    free(serial);
}

void dgx_tcl_uart_rs485_free(dgx_tcl_uart_rs485_t *serial)
{
    atomic_store(&serial->closing, true);
    release_serial(serial);
}

dgx_tcl_status_t dgx_tcl_uart_rs485_uart_rs485_new(dgx_tcl_call_t *call, int32_t port, int32_t tx, int32_t rx, int32_t rts,
    int32_t baud, int32_t bits, dgx_tcl_uart_rs485_parity_t parity, dgx_tcl_uart_rs485_stop_t stop,
    int32_t rx_buffer, int32_t tx_buffer, bool invert_rts)
{
    dgx_tcl_uart_rs485_t *serial = calloc(1, sizeof *serial);
    if (!serial) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&serial->refs, 1);
    atomic_init(&serial->busy, false);
    atomic_init(&serial->closing, false);
    serial->port = port;
    esp_err_t err = extra_rs485_open(port, tx, rx, rts, baud, bits,
        parity == DGX_TCL_UART_RS485_PARITY_EVEN ? UART_PARITY_EVEN : parity == DGX_TCL_UART_RS485_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_DISABLE,
        stop == DGX_TCL_UART_RS485_STOP_TWO ? UART_STOP_BITS_2 : UART_STOP_BITS_1, rx_buffer, tx_buffer, invert_rts);
    if (err != ESP_OK) {free(serial); return extra_error(call, err);}
    serial->worker = extra_io_acquire();
    if (!serial->worker) {release_serial(serial); return extra_error(call, ESP_ERR_NO_MEM);}
    return dgx_tcl_return_instance(call, serial);
}

static bool cancelled(extra_io_job_t *job)
{
    dgx_tcl_uart_rs485_t *serial = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&serial->closing);
}

static esp_err_t run_write(extra_io_job_t *job)
{
    dgx_tcl_uart_rs485_t *serial = job->object;
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    int64_t deadline = job->timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)job->timeout * 1000;
    int sent = uart_write_bytes(serial->port, job->data, job->input_size);
    if (sent < 0) return ESP_FAIL;
    /* Wait for the final stop bit and the driver's direction change before
     * releasing the port, even if the script was cancelled meanwhile. */
    esp_err_t err = uart_wait_tx_done(serial->port, portMAX_DELAY);
    if (err != ESP_OK) return err;
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    if (esp_timer_get_time() > deadline) return ESP_ERR_TIMEOUT;
    job->argument = sent;
    return ESP_OK;
}

static dgx_tcl_status_t write_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_int(call, job->argument);
}

static void release_job(void *object)
{
    dgx_tcl_uart_rs485_t *serial = object;
    atomic_store(&serial->busy, false);
    release_serial(serial);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_uart_rs485_t *self, extra_io_job_t *job)
{
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_store(&self->busy, true);
    atomic_fetch_add(&self->refs, 1);
    job->object = self;
    job->release = release_job;
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_uart_rs485_uart_rs485_write(dgx_tcl_call_t *call, dgx_tcl_uart_rs485_t *self, dgx_tcl_bytes_t data, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (timeout < -1 || !timeout || data.len > INT32_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!data.len) return dgx_tcl_return_int(call, 0);
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("RS-485 write requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(data.data, data.len, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_write;
    job->result = write_result;
    job->timeout = timeout;
    return submit(call, self, job);
}

/* Reads poll the driver's receive buffer from the script, so a silent line
 * holds neither the shared bus worker nor the interpreter's task. */
typedef struct {
    dgx_tcl_uart_rs485_t *owner;
    int64_t deadline;
    size_t received;
    uint8_t data[];
} read_state_t;

static void finish_read(dgx_tcl_call_t *call)
{
    read_state_t *state = (read_state_t *)call->state;
    if (!state) return;
    dgx_tcl_uart_rs485_t *serial = state->owner;
    free(state);
    call->state = 0;
    atomic_store(&serial->busy, false);
    release_serial(serial);
}

dgx_tcl_status_t dgx_tcl_uart_rs485_uart_rs485_read(dgx_tcl_call_t *call, dgx_tcl_uart_rs485_t *self, int32_t count, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        finish_read(call);
        return DGX_TCL_OK;
    }
    if (!self) {
        finish_read(call);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (count < 0 || timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!count) return dgx_tcl_return_bytes(call, NULL, 0);
        if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("RS-485 read requires a script that can wait"));
        read_state_t *state = malloc(sizeof *state + (size_t)count);
        if (!state) return extra_error(call, ESP_ERR_NO_MEM);
        state->owner = self;
        state->deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
        state->received = 0;
        atomic_store(&self->busy, true);
        atomic_fetch_add(&self->refs, 1);
        call->state = (uintptr_t)state;
    }
    read_state_t *state = (read_state_t *)call->state;
    int n = uart_read_bytes(self->port, state->data + state->received, (size_t)count - state->received, 0);
    if (n < 0) {
        finish_read(call);
        return extra_error(call, ESP_FAIL);
    }
    state->received += n;
    if (state->received < (size_t)count && esp_timer_get_time() < state->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = dgx_tcl_return_bytes(call, state->data, state->received);
    finish_read(call);
    return status;
}

dgx_tcl_status_t dgx_tcl_uart_rs485_uart_rs485_available(dgx_tcl_call_t *call, dgx_tcl_uart_rs485_t *self)
{
    size_t count;
    esp_err_t err = uart_get_buffered_data_len(self->port, &count);
    return err == ESP_OK ? dgx_tcl_return_int(call, count) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_uart_rs485_uart_rs485_flush(dgx_tcl_call_t *call, dgx_tcl_uart_rs485_t *self)
{
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = uart_flush_input(self->port);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_uart_rs485_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_uart_rs485_commands, NULL);
}
