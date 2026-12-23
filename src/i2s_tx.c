#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "io.h"
#include "pcm.h"
#include "extra_i2s_tx_tcl.h"

enum { DMA_FRAMES = 128, DMA_BUFFERS = 4 };

struct dgx_tcl_i2s_tx {
    i2s_chan_handle_t channel;
    extra_io_worker_t *worker;
    uint32_t rate;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool stopping;
};

static void release_output(dgx_tcl_i2s_tx_t *output)
{
    if (atomic_fetch_sub(&output->refs, 1) != 1) return;
    if (output->channel) {
        esp_err_t err = i2s_del_channel(output->channel);
        if (err != ESP_OK) ESP_LOGE("tcl_i2s", "delete: %s", esp_err_to_name(err));
    }
    if (output->worker) extra_io_release(output->worker);
    free(output);
}

void dgx_tcl_i2s_tx_free(dgx_tcl_i2s_tx_t *output)
{
    atomic_store(&output->stopping, true);
    release_output(output);
}

static bool output_pin(int32_t pin)
{
    return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

static bool valid_port(int32_t port)
{
#ifdef SOC_I2S_NUM
    /* SOC_I2S_NUM is unsigned: compared as it is, the -1 of auto would be over it */
    return port >= -1 && port < (int32_t)SOC_I2S_NUM;
#else
    /* IDF 6 uses -1 for auto and validates the controller number itself. */
    return port >= -1 && port <= 2;
#endif
}

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_new(dgx_tcl_call_t *call, int32_t bclk, int32_t ws, int32_t dout,
    int32_t mclk, int32_t port, int32_t rate)
{
    if (!output_pin(bclk) || !output_pin(ws) || !output_pin(dout) ||
        (mclk != -1 && !output_pin(mclk)) || bclk == ws || bclk == dout || ws == dout ||
        mclk == bclk || mclk == ws || mclk == dout || !valid_port(port) ||
        rate < 8000 || rate > 192000) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_i2s_tx_t *output = calloc(1, sizeof *output);
    if (!output) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&output->refs, 1);
    atomic_init(&output->busy, false);
    atomic_init(&output->stopping, false);
    output->rate = rate;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(port < 0 ? I2S_NUM_AUTO : port, I2S_ROLE_MASTER);
    channel.dma_desc_num = DMA_BUFFERS;
    channel.dma_frame_num = DMA_FRAMES;
    channel.auto_clear = true;
    esp_err_t err = i2s_new_channel(&channel, &output->channel, NULL);
    if (err == ESP_OK) {
        const i2s_std_config_t config = {
            .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
            .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
            .gpio_cfg = {.mclk = mclk, .bclk = bclk, .ws = ws, .dout = dout, .din = I2S_GPIO_UNUSED},
        };
        err = i2s_channel_init_std_mode(output->channel, &config);
    }
    if (err == ESP_OK) {
        output->worker = extra_io_acquire_audio();
        if (!output->worker) err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        release_output(output);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, output);
}

static bool stopped(extra_io_job_t *job)
{
    dgx_tcl_i2s_tx_t *output = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&output->stopping);
}

static size_t fill_frames(int16_t *buffer, const dgx_tcl_pcm_t *pcm, size_t offset, size_t frames)
{
    size_t count = frames - offset;
    if (count > DMA_FRAMES) count = DMA_FRAMES;
    for (size_t i = 0; i < count; ++i) {
        buffer[2 * i] = extra_pcm_sample(pcm, offset + i, 0);
        buffer[2 * i + 1] = extra_pcm_sample(pcm, offset + i, 1);
    }
    memset(buffer + 2 * count, 0, (DMA_FRAMES - count) * 2 * sizeof *buffer);
    return count;
}

static esp_err_t write_block(extra_io_job_t *job, const int16_t *data, size_t size)
{
    dgx_tcl_i2s_tx_t *output = job->object;
    size_t written = 0;
    esp_err_t err = i2s_channel_write(output->channel, data, size, &written, 100);
    if (err != ESP_OK) return err;
    return written == size ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

static esp_err_t run_play(extra_io_job_t *job)
{
    dgx_tcl_i2s_tx_t *output = job->object;
    const dgx_tcl_pcm_t *pcm = (const dgx_tcl_pcm_t *)job->data;
    if (stopped(job)) return ESP_ERR_INVALID_STATE;
    size_t frames = extra_pcm_frames(pcm), offset = 0;
    int16_t block[DMA_FRAMES * 2];
    /* Fill the complete initial DMA ring, including silence for a short clip. */
    for (unsigned i = 0; i < DMA_BUFFERS; ++i) {
        offset += fill_frames(block, pcm, offset, frames);
        size_t loaded = 0;
        esp_err_t err = i2s_channel_preload_data(output->channel, block, sizeof block, &loaded);
        if (err != ESP_OK) return err;
        if (loaded != sizeof block) return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = i2s_channel_enable(output->channel);
    if (err != ESP_OK) return err;
    while (offset < frames && !stopped(job)) {
        offset += fill_frames(block, pcm, offset, frames);
        err = write_block(job, block, sizeof block);
        if (err != ESP_OK) break;
    }
    /* Refill every DMA descriptor with silence, ensuring the last audio
     * descriptor has gone out before stopping the clocks. */
    memset(block, 0, sizeof block);
    for (unsigned i = 0; err == ESP_OK && i < DMA_BUFFERS && !stopped(job); ++i) {
        err = write_block(job, block, sizeof block);
    }
    esp_err_t disable = i2s_channel_disable(output->channel);
    if (err == ESP_OK) err = disable;
    if (stopped(job)) return ESP_ERR_INVALID_STATE;
    job->argument = frames;
    return err;
}

static void release_job(void *object)
{
    dgx_tcl_i2s_tx_t *output = object;
    atomic_store(&output->busy, false);
    release_output(output);
}

static dgx_tcl_status_t play_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_int(call, job->argument);
}

static dgx_tcl_status_t start_play(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *output, const dgx_tcl_pcm_t *pcm, bool copy)
{
    if (!extra_pcm_valid(pcm) || pcm->rate != output->rate || extra_pcm_frames(pcm) > INT32_MAX)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!pcm->size) return dgx_tcl_return_int(call, 0);
    if (atomic_load(&output->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("I2S playback requires a script that can wait"));
    if (copy && pcm->size > SIZE_MAX - sizeof *pcm) return extra_error(call, ESP_ERR_INVALID_SIZE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof *pcm + (copy ? pcm->size : 0), 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    dgx_tcl_pcm_t *source = (dgx_tcl_pcm_t *)job->data;
    *source = *pcm;
    if (copy) {
        memcpy(job->data + sizeof *pcm, pcm->data, pcm->size);
        source->data = job->data + sizeof *pcm;
    }
    atomic_store(&output->stopping, false);
    atomic_store(&output->busy, true);
    atomic_fetch_add(&output->refs, 1);
    job->object = output;
    job->run = run_play;
    job->release = release_job;
    job->result = play_result;
    return extra_io_submit(call, output->worker, job);
}

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_write(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *self, dgx_tcl_bytes_t data,
    int32_t bits, int32_t channels)
{
    if (call->entry) return extra_io_resume(call);
    if ((bits != 8 && bits != 16) || (channels != 1 && channels != 2)) return extra_error(call, ESP_ERR_INVALID_ARG);
    const dgx_tcl_pcm_t pcm = {.data = data.data, .size = data.len, .rate = self->rate, .bits = bits, .channels = channels};
    return start_play(call, self, &pcm, true);
}

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_play(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *self, dgx_tcl_value_t sample)
{
    if (call->entry) return extra_io_resume(call);
    void *pcm;
    if (dgx_tcl_value_ref(call, sample, &dgx_tcl_pcm_type, &pcm) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return start_play(call, self, pcm, false);
}

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_busy(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->busy));
}

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_stop(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *self)
{
    atomic_store(&self->stopping, true);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_i2s_tx_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_i2s_tx_commands, NULL);
}
