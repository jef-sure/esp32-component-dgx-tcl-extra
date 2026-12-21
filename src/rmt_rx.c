#include <stdatomic.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "soc/soc_caps.h"
#include "sdkconfig.h"
#include "extra_rmt_rx_tcl.h"

#if !SOC_RMT_SUPPORT_RX_PINGPONG
/* ESP-IDF 6 no longer lists the channel count among the SoC capabilities. */
#if defined(SOC_RMT_CHANNELS_PER_GROUP)
#define RX_CHANNELS SOC_RMT_CHANNELS_PER_GROUP
#elif CONFIG_IDF_TARGET_ESP32
#define RX_CHANNELS 8
#elif CONFIG_IDF_TARGET_ESP32S2
#define RX_CHANNELS 4
#else
#error "RMT channel count of this chip is unknown"
#endif
#endif

struct dgx_tcl_rmt_rx {
    rmt_channel_handle_t channel;
    rmt_symbol_word_t *buffer;
    size_t capacity;
    atomic_bool done;
    atomic_uint received;
    unsigned refs;
    bool enabled;
    bool busy;
    bool closing;
};

typedef struct {
    dgx_tcl_rmt_rx_t *input;
    int64_t deadline;
} receive_t;

static bool IRAM_ATTR receive_done(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event, void *arg)
{
    dgx_tcl_rmt_rx_t *input = arg;
    atomic_store(&input->received, event->num_symbols);
    atomic_store(&input->done, true);
    return false;
}

static void release_input(dgx_tcl_rmt_rx_t *input)
{
    if (--input->refs) return;
    if (input->enabled) rmt_disable(input->channel);
    if (input->channel) rmt_del_channel(input->channel);
    free(input->buffer);
    free(input);
}

void dgx_tcl_rmt_rx_free(dgx_tcl_rmt_rx_t *input)
{
    input->closing = true;
    if (input->enabled && rmt_disable(input->channel) == ESP_OK) input->enabled = false;
    release_input(input);
}

dgx_tcl_status_t dgx_tcl_rmt_rx_rmt_rx_new(dgx_tcl_call_t *call, int32_t pin, int32_t resolution, bool invert, int32_t symbols)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(pin) || resolution <= 0 || symbols <= 0 ||
#if !SOC_RMT_SUPPORT_RX_PINGPONG
        symbols > SOC_RMT_MEM_WORDS_PER_CHANNEL * RX_CHANNELS ||
#endif
        (size_t)symbols > SIZE_MAX / sizeof(rmt_symbol_word_t)) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_rmt_rx_t *input = heap_caps_calloc(1, sizeof *input, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!input) return extra_error(call, ESP_ERR_NO_MEM);
    input->refs = 1;
    input->capacity = symbols;
    atomic_init(&input->done, false);
    atomic_init(&input->received, 0);
    input->buffer = heap_caps_malloc(symbols * sizeof *input->buffer, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    esp_err_t err = ESP_ERR_NO_MEM;
    if (input->buffer) {
#if SOC_RMT_SUPPORT_RX_PINGPONG
        /* The driver refills the user buffer from one block in ping-pong mode. */
        size_t block = SOC_RMT_MEM_WORDS_PER_CHANNEL;
#else
        /* Without ping-pong the hardware memory holds the whole frame, and
         * the driver truncates longer frames silently. Reserve enough blocks. */
        size_t block = ((size_t)symbols + SOC_RMT_MEM_WORDS_PER_CHANNEL - 1) / SOC_RMT_MEM_WORDS_PER_CHANNEL *
            SOC_RMT_MEM_WORDS_PER_CHANNEL;
#endif
        const rmt_rx_channel_config_t config = {.gpio_num = pin, .clk_src = RMT_CLK_SRC_DEFAULT,
            .resolution_hz = resolution, .mem_block_symbols = block, .flags.invert_in = invert};
        err = rmt_new_rx_channel(&config, &input->channel);
    }
    if (err == ESP_OK) {
        const rmt_rx_event_callbacks_t callbacks = {.on_recv_done = receive_done};
        err = rmt_rx_register_event_callbacks(input->channel, &callbacks, input);
    }
    if (err != ESP_OK) {
        release_input(input);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, input);
}

static esp_err_t finish(dgx_tcl_call_t *call)
{
    receive_t *state = (receive_t *)call->state;
    if (!state) return ESP_OK;
    dgx_tcl_rmt_rx_t *input = state->input;
    esp_err_t err = ESP_OK;
    if (input->enabled) {
        err = rmt_disable(input->channel);
        if (err == ESP_OK) input->enabled = false;
    }
    input->busy = false;
    free(state);
    call->state = 0;
    release_input(input);
    return err;
}

static dgx_tcl_status_t append_pulse(dgx_tcl_call_t *call, unsigned duration, unsigned level)
{
    if (!duration) return DGX_TCL_OK;
    if (dgx_tcl_append_int(call, duration) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int(call, level);
}

dgx_tcl_status_t dgx_tcl_rmt_rx_rmt_rx_receive(dgx_tcl_call_t *call, dgx_tcl_rmt_rx_t *self,
    int32_t min_ns, int32_t max_ns, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        finish(call);
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (min_ns < 0 || max_ns <= min_ns || timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (self->busy || self->enabled) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("RMT reception requires a script that can wait"));
        receive_t *state = calloc(1, sizeof *state);
        if (!state) return extra_error(call, ESP_ERR_NO_MEM);
        state->input = self;
        state->deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
        self->refs++;
        self->busy = true;
        call->state = (uintptr_t)state;
        atomic_store(&self->done, false);
        atomic_store(&self->received, 0);
        esp_err_t err = rmt_enable(self->channel);
        if (err == ESP_OK) {
            self->enabled = true;
            const rmt_receive_config_t config = {.signal_range_min_ns = min_ns, .signal_range_max_ns = max_ns};
            err = rmt_receive(self->channel, self->buffer, self->capacity * sizeof *self->buffer, &config);
        }
        if (err != ESP_OK) {
            finish(call);
            return extra_error(call, err);
        }
    }
    receive_t *state = (receive_t *)call->state;
    if (self->closing) {
        finish(call);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    bool done = atomic_load(&self->done);
    if (!done && esp_timer_get_time() < state->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (done) {
        size_t count = atomic_load(&self->received);
        /* The receiver ends a frame with a zero duration. A frame cut off
         * because the buffer or the channel memory was full has none, and
         * the driver reports the cut only in a debug message. */
        if (count > self->capacity ||
            (count && self->buffer[count - 1].duration0 && self->buffer[count - 1].duration1))
            status = extra_error(call, ESP_ERR_INVALID_SIZE);
        for (size_t i = 0; status == DGX_TCL_OK && i < count; ++i) {
            rmt_symbol_word_t symbol = self->buffer[i];
            status = append_pulse(call, symbol.duration0, symbol.level0);
            if (status == DGX_TCL_OK) status = append_pulse(call, symbol.duration1, symbol.level1);
        }
    }
    esp_err_t err = finish(call);
    return status == DGX_TCL_OK && err != ESP_OK ? extra_error(call, err) : status;
}

dgx_tcl_status_t dgx_tcl_rmt_rx_rmt_rx_busy(dgx_tcl_call_t *call, dgx_tcl_rmt_rx_t *self)
{
    return dgx_tcl_return_bool(call, self->busy);
}

dgx_tcl_status_t dgx_tcl_extra_rmt_rx_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_rmt_rx_commands, NULL);
}
