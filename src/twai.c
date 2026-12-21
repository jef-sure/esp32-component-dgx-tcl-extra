#include <stdlib.h>
#include <string.h>
/* The handle-based classic CAN API is available in both IDF 5 and 6. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcpp"
#include "driver/twai.h"
#pragma GCC diagnostic pop
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "extra_twai_tcl.h"

struct dgx_tcl_twai {twai_handle_t handle;};

typedef struct {
    int64_t deadline;
    twai_message_t message;
} frame_wait_t;

void dgx_tcl_twai_free(dgx_tcl_twai_t *bus)
{
    twai_status_info_t status;
    if (twai_get_status_info_v2(bus->handle, &status) == ESP_OK && status.state == TWAI_STATE_RUNNING)
        twai_stop_v2(bus->handle);
    /* The driver refuses to uninstall during bus-off recovery. Recovery
     * takes 128 sequences of 11 recessive bits, under 30 ms at 50 kbit/s
     * on an idle bus; wait a bounded time for it to reach the stopped state. */
    for (int64_t deadline = esp_timer_get_time() + 100000;
         twai_get_status_info_v2(bus->handle, &status) == ESP_OK && status.state == TWAI_STATE_RECOVERING &&
         esp_timer_get_time() < deadline;) vTaskDelay(1);
    esp_err_t err = twai_driver_uninstall_v2(bus->handle);
    if (err != ESP_OK) ESP_LOGE("tcl_twai", "uninstall: %s", esp_err_to_name(err));
    free(bus);
}

static bool timing(int baud, twai_timing_config_t *config)
{
    switch (baud) {
    case 50000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_50KBITS(); return true;
    case 100000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_100KBITS(); return true;
    case 125000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_125KBITS(); return true;
    case 250000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_250KBITS(); return true;
    case 500000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_500KBITS(); return true;
    case 1000000: *config = (twai_timing_config_t)TWAI_TIMING_CONFIG_1MBITS(); return true;
    default: return false;
    }
}

dgx_tcl_status_t dgx_tcl_twai_twai_new(dgx_tcl_call_t *call, int32_t tx, int32_t rx, int32_t port,
    int32_t baud, dgx_tcl_twai_mode_t mode, int32_t tx_queue, int32_t rx_queue)
{
    twai_timing_config_t bit_timing;
    if (tx < 0 || tx >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(tx) || rx < 0 || rx >= GPIO_NUM_MAX ||
        !GPIO_IS_VALID_GPIO(rx) || tx == rx || port < 0 || tx_queue <= 0 || rx_queue <= 0 || !timing(baud, &bit_timing))
        return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_twai_t *bus = calloc(1, sizeof *bus);
    if (!bus) return extra_error(call, ESP_ERR_NO_MEM);
    twai_mode_t driver_mode = mode == DGX_TCL_TWAI_MODE_NOACK ? TWAI_MODE_NO_ACK :
        mode == DGX_TCL_TWAI_MODE_LISTEN ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL;
    twai_general_config_t config = TWAI_GENERAL_CONFIG_DEFAULT_V2(port, tx, rx, driver_mode);
    config.tx_queue_len = tx_queue;
    config.rx_queue_len = rx_queue;
    const twai_filter_config_t filter = TWAI_FILTER_CONFIG_ACCEPT_ALL();
    esp_err_t err = twai_driver_install_v2(&config, &bit_timing, &filter, &bus->handle);
    if (err != ESP_OK) {free(bus); return extra_error(call, err);}
    return dgx_tcl_return_instance(call, bus);
}

dgx_tcl_status_t dgx_tcl_twai_twai_start(dgx_tcl_call_t *call, dgx_tcl_twai_t *self)
{
    esp_err_t err = twai_start_v2(self->handle);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_twai_twai_stop(dgx_tcl_call_t *call, dgx_tcl_twai_t *self)
{
    esp_err_t err = twai_stop_v2(self->handle);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_twai_twai_recover(dgx_tcl_call_t *call, dgx_tcl_twai_t *self)
{
    esp_err_t err = twai_initiate_recovery_v2(self->handle);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

static dgx_tcl_status_t frame_result(dgx_tcl_call_t *call, const twai_message_t *message)
{
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("id")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, message->identifier) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("extended")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, message->extd) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("remote")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, message->rtr) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("dlc")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, message->data_length_code) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK ||
        dgx_tcl_append_bytes(call, message->data, message->rtr ? 0 : (message->data_length_code > 8 ? 8 : message->data_length_code)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

static dgx_tcl_status_t transfer(dgx_tcl_call_t *call, dgx_tcl_twai_t *bus, const twai_message_t *message, int32_t timeout, bool send)
{
    frame_wait_t *wait = (frame_wait_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !bus) {
        free(wait);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("TWAI wait requires a script that can wait"));
        wait = calloc(1, sizeof *wait);
        if (!wait) return extra_error(call, ESP_ERR_NO_MEM);
        if (message) wait->message = *message;
        wait->deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
        call->state = (uintptr_t)wait;
    }
    esp_err_t err = send ? twai_transmit_v2(bus->handle, &wait->message, 0) : twai_receive_v2(bus->handle, &wait->message, 0);
    if (err == ESP_ERR_TIMEOUT && esp_timer_get_time() < wait->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t result = DGX_TCL_OK;
    if (err == ESP_OK && !send) result = frame_result(call, &wait->message);
    else if (err != ESP_OK && (send || err != ESP_ERR_TIMEOUT)) result = extra_error(call, err);
    free(wait);
    call->state = 0;
    return result;
}

dgx_tcl_status_t dgx_tcl_twai_twai_send(dgx_tcl_call_t *call, dgx_tcl_twai_t *self, int32_t id,
    dgx_tcl_bytes_t data, bool extended, bool remote, int32_t dlc, int32_t timeout)
{
    if (call->entry) return transfer(call, self, NULL, timeout, true);
    if (dlc == -1) dlc = data.len <= 8 ? data.len : 9;
    if (id < 0 || id > (extended ? 0x1fffffff : 0x7ff) || data.len > 8 || dlc < 0 || dlc > 8 ||
        (remote ? data.len != 0 : data.len != (size_t)dlc)) return extra_error(call, ESP_ERR_INVALID_ARG);
    twai_message_t message = {.identifier = id, .extd = extended, .rtr = remote, .data_length_code = dlc};
    if (data.len) memcpy(message.data, data.data, data.len);
    return transfer(call, self, &message, timeout, true);
}

dgx_tcl_status_t dgx_tcl_twai_twai_receive(dgx_tcl_call_t *call, dgx_tcl_twai_t *self, int32_t timeout)
{
    return transfer(call, self, NULL, timeout, false);
}

dgx_tcl_status_t dgx_tcl_twai_twai_status(dgx_tcl_call_t *call, dgx_tcl_twai_t *self)
{
    twai_status_info_t status;
    esp_err_t err = twai_get_status_info_v2(self->handle, &status);
    if (err != ESP_OK) return extra_error(call, err);
    const char *names[] = {"stopped", "running", "bus_off", "recovering"};
    const char *state = (unsigned)status.state < sizeof names / sizeof names[0] ? names[status.state] : "unknown";
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("state")) != DGX_TCL_OK || dgx_tcl_append_str(call, state, strlen(state)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("tx_pending")) != DGX_TCL_OK || dgx_tcl_append_int(call, status.msgs_to_tx) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("rx_pending")) != DGX_TCL_OK || dgx_tcl_append_int(call, status.msgs_to_rx) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("tx_errors")) != DGX_TCL_OK || dgx_tcl_append_int(call, status.tx_error_counter) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("rx_errors")) != DGX_TCL_OK || dgx_tcl_append_int(call, status.rx_error_counter) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_twai_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_twai_commands, NULL);
}
