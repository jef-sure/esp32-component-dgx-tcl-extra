#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_timer.h"
#include "io.h"
#include "extra_rmt_tx_tcl.h"

struct dgx_tcl_rmt_tx {
    rmt_channel_handle_t channel;
    rmt_encoder_handle_t encoder;
    extra_io_worker_t *worker;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool closing;
    bool idle;
};

static void release_output(dgx_tcl_rmt_tx_t *output)
{
    if (atomic_fetch_sub(&output->refs, 1) != 1) return;
    if (output->encoder) rmt_del_encoder(output->encoder);
    if (output->channel) rmt_del_channel(output->channel);
    if (output->worker) extra_io_release(output->worker);
    free(output);
}

void dgx_tcl_rmt_tx_free(dgx_tcl_rmt_tx_t *output)
{
    atomic_store(&output->closing, true);
    release_output(output);
}

dgx_tcl_status_t dgx_tcl_rmt_tx_rmt_tx_new(dgx_tcl_call_t *call, int32_t pin, int32_t resolution, bool invert, bool idle)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(pin) || resolution <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_rmt_tx_t *output = calloc(1, sizeof *output);
    if (!output) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&output->refs, 1);
    atomic_init(&output->busy, false);
    atomic_init(&output->closing, false);
    output->idle = idle;
    const rmt_tx_channel_config_t config = {.gpio_num = pin, .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = resolution, .mem_block_symbols = 64, .trans_queue_depth = 1, .flags.invert_out = invert};
    esp_err_t err = rmt_new_tx_channel(&config, &output->channel);
    if (err == ESP_OK) {
        const rmt_copy_encoder_config_t copy = {};
        err = rmt_new_copy_encoder(&copy, &output->encoder);
    }
    if (err == ESP_OK) {
        output->worker = extra_io_acquire();
        if (!output->worker) err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        release_output(output);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, output);
}

static bool cancelled(extra_io_job_t *job)
{
    dgx_tcl_rmt_tx_t *output = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&output->closing);
}

static esp_err_t run_send(extra_io_job_t *job)
{
    dgx_tcl_rmt_tx_t *output = job->object;
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = rmt_enable(output->channel);
    if (err != ESP_OK) return err;
    const rmt_transmit_config_t config = {.flags.eot_level = output->idle};
    err = rmt_transmit(output->channel, output->encoder, job->data, job->input_size, &config);
    if (err == ESP_OK) {
        int64_t deadline = job->timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)job->timeout * 1000;
        do {
            err = rmt_tx_wait_all_done(output->channel, 20);
        } while (err == ESP_ERR_TIMEOUT && !cancelled(job) && esp_timer_get_time() < deadline);
    }
    esp_err_t disable = rmt_disable(output->channel);
    if (err == ESP_OK) err = disable;
    return cancelled(job) ? ESP_ERR_INVALID_STATE : err;
}

static void release_job(void *object)
{
    dgx_tcl_rmt_tx_t *output = object;
    atomic_store(&output->busy, false);
    release_output(output);
}

static dgx_tcl_status_t send_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_int(call, job->argument);
}

dgx_tcl_status_t dgx_tcl_rmt_tx_rmt_tx_send(dgx_tcl_call_t *call, dgx_tcl_rmt_tx_t *self, dgx_tcl_list_t pulses, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    size_t count = dgx_tcl_list_count(pulses);
    if (count % 2 || count / 2 > INT32_MAX || timeout < -1 || !timeout) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!count) return dgx_tcl_return_int(call, 0);
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("RMT transmission requires a script that can wait"));
    size_t symbols = (count / 2 + 1) / 2;
    extra_io_job_t *job = extra_io_job_new(NULL, symbols * sizeof(rmt_symbol_word_t), 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    rmt_symbol_word_t *data = (rmt_symbol_word_t *)job->data;
    for (size_t i = 0; i < count; i += 2) {
        int32_t duration, level;
        if (dgx_tcl_list_int(call, pulses, i, &duration) != DGX_TCL_OK || dgx_tcl_list_int(call, pulses, i + 1, &level) != DGX_TCL_OK) {
            free(job);
            return DGX_TCL_ERROR;
        }
        if (duration <= 0 || duration > 32767 || level < 0 || level > 1) {
            free(job);
            return extra_error(call, ESP_ERR_INVALID_ARG);
        }
        if (i % 4) {
            data[i / 4].duration1 = duration;
            data[i / 4].level1 = level;
        } else {
            data[i / 4].duration0 = duration;
            data[i / 4].level0 = level;
        }
    }
    atomic_store(&self->busy, true);
    atomic_fetch_add(&self->refs, 1);
    job->object = self;
    job->run = run_send;
    job->release = release_job;
    job->result = send_result;
    job->timeout = timeout;
    job->argument = count / 2;
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_rmt_tx_rmt_tx_busy(dgx_tcl_call_t *call, dgx_tcl_rmt_tx_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->busy));
}

dgx_tcl_status_t dgx_tcl_extra_rmt_tx_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_rmt_tx_commands, NULL);
}
