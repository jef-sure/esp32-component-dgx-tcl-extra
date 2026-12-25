#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "io.h"
#include "extra_i2s_rx_tcl.h"

enum { DMA_FRAMES = 128, DMA_BUFFERS = 4 };

struct dgx_tcl_i2s_rx {
    i2s_chan_handle_t channel;
    extra_io_worker_t *worker;
    unsigned sample_bytes;
    dgx_tcl_i2s_rx_slot_t slot;
    atomic_uint refs;
    atomic_bool busy, stopping, destroyed;
};

static void release_input(dgx_tcl_i2s_rx_t *input)
{
    if (atomic_fetch_sub(&input->refs, 1) != 1) return;
    if (input->channel) {
        esp_err_t err = i2s_del_channel(input->channel);
        if (err != ESP_OK) ESP_LOGE("tcl_i2s", "delete RX: %s", esp_err_to_name(err));
    }
    if (input->worker) extra_io_release(input->worker);
    free(input);
}

void dgx_tcl_i2s_rx_free(dgx_tcl_i2s_rx_t *input)
{
    atomic_store(&input->destroyed, true);
    atomic_store(&input->stopping, true);
    release_input(input);
}

static bool valid_pin(int32_t pin, bool output)
{
    return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_GPIO(pin) && (!output || GPIO_IS_VALID_OUTPUT_GPIO(pin));
}

static bool valid_port(int32_t port)
{
#ifdef SOC_I2S_NUM
    /* SOC_I2S_NUM is unsigned: compared as it is, the -1 of auto would be over it */
    return port >= -1 && port < (int32_t)SOC_I2S_NUM;
#else
    return port >= -1 && port <= 2;
#endif
}

dgx_tcl_status_t dgx_tcl_i2s_rx_i2s_rx_new(dgx_tcl_call_t *call, int32_t bclk, int32_t ws, int32_t din,
    int32_t mclk, int32_t port, int32_t rate, int32_t bits, dgx_tcl_i2s_rx_slot_t slot, dgx_tcl_i2s_rx_role_t role)
{
    bool master = role == DGX_TCL_I2S_RX_ROLE_MASTER;
    if (!valid_pin(bclk, master) || !valid_pin(ws, master) || !valid_pin(din, false) ||
        (mclk != -1 && !valid_pin(mclk, true)) || bclk == ws || bclk == din || ws == din ||
        mclk == bclk || mclk == ws || mclk == din || !valid_port(port) ||
        rate < 8000 || rate > 192000 || (bits != 16 && bits != 32)) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_i2s_rx_t *input = calloc(1, sizeof *input);
    if (!input) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&input->refs, 1);
    atomic_init(&input->busy, false);
    atomic_init(&input->stopping, false);
    atomic_init(&input->destroyed, false);
    input->sample_bytes = bits / 8;
    input->slot = slot;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(port < 0 ? I2S_NUM_AUTO : port, master ? I2S_ROLE_MASTER : I2S_ROLE_SLAVE);
    channel.dma_desc_num = DMA_BUFFERS;
    channel.dma_frame_num = DMA_FRAMES;
    esp_err_t err = i2s_new_channel(&channel, NULL, &input->channel);
    if (err == ESP_OK) {
        i2s_data_bit_width_t width = bits == 16 ? I2S_DATA_BIT_WIDTH_16BIT : I2S_DATA_BIT_WIDTH_32BIT;
        const i2s_std_config_t config = {
            .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(width, I2S_SLOT_MODE_STEREO),
            .gpio_cfg = {.mclk = mclk, .bclk = bclk, .ws = ws, .dout = I2S_GPIO_UNUSED, .din = din},
        };
        err = i2s_channel_init_std_mode(input->channel, &config);
    }
    if (err == ESP_OK) {
        /* Each receiver reads in its own task: a long or endless read on
         * one controller must not hold up reads on another. */
        input->worker = extra_io_worker_new("tcl_i2s_rx", 4096);
        if (!input->worker) err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        release_input(input);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, input);
}

static bool stopped(extra_io_job_t *job)
{
    dgx_tcl_i2s_rx_t *input = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&input->stopping);
}

/* A read that was stopped gives what it has recorded; that of a destroyed object fails. */
static esp_err_t stop_error(extra_io_job_t *job)
{
    dgx_tcl_i2s_rx_t *input = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&input->destroyed) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

static size_t output_frame_size(const dgx_tcl_i2s_rx_t *input)
{
    return input->sample_bytes * (input->slot == DGX_TCL_I2S_RX_SLOT_STEREO ? 2 : 1);
}

static void copy_frames(dgx_tcl_i2s_rx_t *input, uint8_t *dst, const uint8_t *src, size_t frames)
{
    size_t width = input->sample_bytes;
    if (input->slot == DGX_TCL_I2S_RX_SLOT_STEREO) memcpy(dst, src, frames * width * 2);
    else {
        if (input->slot == DGX_TCL_I2S_RX_SLOT_RIGHT) src += width;
        for (size_t i = 0; i < frames; ++i) memcpy(dst + i * width, src + i * width * 2, width);
    }
}

static esp_err_t run_read(extra_io_job_t *job)
{
    dgx_tcl_i2s_rx_t *input = job->object;
    if (stopped(job)) {
        job->output_size = 0;
        return stop_error(job);
    }
    esp_err_t err = i2s_channel_enable(input->channel);
    if (err != ESP_OK) return err;
    int64_t deadline = job->timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)job->timeout * 1000;
    const size_t frame_size = input->sample_bytes * 2, output_size = output_frame_size(input);
    const size_t frames = job->argument;
    size_t offset = 0, pending = 0;
    uint8_t block[DMA_FRAMES * 8];
    while (offset < frames && !stopped(job)) {
        int64_t now = esp_timer_get_time();
        if (now >= deadline) break;
        uint32_t timeout = deadline - now > 20000 ? 20 : (uint32_t)((deadline - now + 999) / 1000);
        size_t count = frames - offset;
        if (count > DMA_FRAMES) count = DMA_FRAMES;
        size_t received = 0;
        err = i2s_channel_read(input->channel, block + pending, count * frame_size - pending, &received, timeout);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) break;
        pending += received;
        size_t complete = pending / frame_size;
        if (complete) {
            copy_frames(input, extra_io_output(job) + offset * output_size, block, complete);
            offset += complete;
            pending -= complete * frame_size;
            if (pending) memmove(block, block + complete * frame_size, pending);
        }
        err = ESP_OK;
    }
    esp_err_t disable = i2s_channel_disable(input->channel);
    if (err == ESP_OK) err = disable;
    if (err == ESP_OK) err = stop_error(job);
    job->output_size = offset * output_size;
    return err;
}

static void release_job(void *arg)
{
    dgx_tcl_i2s_rx_t *input = arg;
    atomic_store(&input->busy, false);
    release_input(input);
}

static dgx_tcl_status_t read_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_bytes(call, extra_io_output(job), job->output_size);
}

dgx_tcl_status_t dgx_tcl_i2s_rx_i2s_rx_read(dgx_tcl_call_t *call, dgx_tcl_i2s_rx_t *self, int32_t frames, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    size_t width = output_frame_size(self);
    if (frames < 0 || timeout < -1 || (size_t)frames > INT32_MAX / width) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!frames || !timeout) return dgx_tcl_return_bytes(call, NULL, 0);
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("I2S capture requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, 0, (size_t)frames * width);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_read;
    job->object = self;
    job->release = release_job;
    job->result = read_result;
    job->argument = frames;
    job->timeout = timeout;
    atomic_store(&self->stopping, false);
    atomic_store(&self->busy, true);
    atomic_fetch_add(&self->refs, 1);
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_i2s_rx_i2s_rx_busy(dgx_tcl_call_t *call, dgx_tcl_i2s_rx_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->busy));
}

dgx_tcl_status_t dgx_tcl_i2s_rx_i2s_rx_stop(dgx_tcl_call_t *call, dgx_tcl_i2s_rx_t *self)
{
    atomic_store(&self->stopping, true);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_i2s_rx_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_i2s_rx_commands, NULL);
}
