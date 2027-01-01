#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "audio.h"
#include "io.h"
#include "extra_i2s_tx_tcl.h"

enum { DMA_FRAMES = 128, DMA_BUFFERS = 4 };

struct dgx_tcl_i2s_tx {
    i2s_chan_handle_t channel;
    extra_io_worker_t *worker;
    uint32_t rate;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool leaving; /* the one that holds it is destroyed and gives it back in a moment */
    atomic_bool stopping;
    atomic_bool closed; /* the script destroyed it */
    atomic_uint stops;  /* the stops, the destruction one of them: a stream ends when there is one more */
    unsigned stream_stops; /* as many as there were when the stream began; the mixer's task alone has it */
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
    atomic_store(&output->closed, true);
    atomic_fetch_add(&output->stops, 1);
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
    atomic_init(&output->leaving, false);
    atomic_init(&output->stopping, false);
    atomic_init(&output->closed, false);
    atomic_init(&output->stops, 0);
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
    if (!extra_pcm_valid(pcm) || extra_pcm_frames(pcm) > INT32_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (pcm->rate != output->rate) {
        char message[64];
        snprintf(message, sizeof message, "the samples are of %u Hz, the output of %u Hz", (unsigned)pcm->rate,
            (unsigned)output->rate);
        return dgx_tcl_error_code(call, message, "ESP_ERR", "ESP_ERR_INVALID_ARG", ESP_ERR_INVALID_ARG);
    }
    if (!pcm->size) return dgx_tcl_return_int(call, 0);
    if (!extra_audio_idle(&output->busy, &output->leaving)) return extra_error(call, ESP_ERR_INVALID_STATE);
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

dgx_tcl_status_t dgx_tcl_i2s_tx_i2s_tx_play(dgx_tcl_call_t *call, dgx_tcl_i2s_tx_t *self, dgx_tcl_value_t sample,
    dgx_tcl_str_t path)
{
    if (call->entry) return extra_io_resume(call);
    if (path.len) {
        /* a WAV file of a pack: its samples are copied for the job only when the pack is not mapped */
        const dgx_romfs_t *pack;
        if (extra_pack_of(call, sample, &pack) != DGX_TCL_OK) return DGX_TCL_ERROR;
        dgx_tcl_pcm_t pcm;
        uint8_t *copy;
        esp_err_t err = extra_wav_open(pack, path.text, &pcm, &copy);
        if (err != ESP_OK) return extra_error(call, err);
        dgx_tcl_status_t status = start_play(call, self, &pcm, copy != NULL);
        free(copy);
        return status;
    }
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
    atomic_fetch_add(&self->stops, 1);
    return DGX_TCL_OK;
}

/* ---- a stream for the mixer: stereo frames at the output's rate, while the output is held */

static unsigned stream_stops(void *object)
{
    return atomic_load(&((dgx_tcl_i2s_tx_t *)object)->stops);
}

static bool stream_closed(void *object)
{
    return atomic_load(&((dgx_tcl_i2s_tx_t *)object)->closed);
}

static bool stream_stopped(const dgx_tcl_i2s_tx_t *output)
{
    return atomic_load(&output->stops) != output->stream_stops;
}

static esp_err_t stream_begin(void *object, unsigned stops)
{
    dgx_tcl_i2s_tx_t *output = object;
    output->stream_stops = stops;
    if (stream_stopped(output)) return ESP_ERR_NOT_FINISHED;
    int16_t block[DMA_FRAMES * 2] = {0};
    for (unsigned i = 0; i < DMA_BUFFERS; ++i) {
        size_t loaded = 0;
        esp_err_t err = i2s_channel_preload_data(output->channel, block, sizeof block, &loaded);
        if (err != ESP_OK) return err;
        if (loaded != sizeof block) return ESP_ERR_INVALID_SIZE;
    }
    return i2s_channel_enable(output->channel);
}

static esp_err_t stream_write(void *object, const int16_t *samples, size_t frames)
{
    dgx_tcl_i2s_tx_t *output = object;
    if (stream_stopped(output)) return ESP_ERR_NOT_FINISHED;
    const size_t size = frames * 2 * sizeof *samples;
    size_t written = 0;
    esp_err_t err = i2s_channel_write(output->channel, samples, size, &written, 1000);
    return err != ESP_OK ? err : written == size ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void stream_end(void *object)
{
    dgx_tcl_i2s_tx_t *output = object;
    /* silence through every descriptor, so the last samples have gone out before the clocks stop; what a stopped output
     * still has is dropped: the next begin fills every descriptor anew */
    int16_t block[DMA_FRAMES * 2] = {0};
    for (unsigned i = 0; i < DMA_BUFFERS && !stream_stopped(output); ++i) {
        size_t written;
        if (i2s_channel_write(output->channel, block, sizeof block, &written, 100) != ESP_OK) break;
    }
    i2s_channel_disable(output->channel);
}

static void stream_leave(void *object)
{
    atomic_store(&((dgx_tcl_i2s_tx_t *)object)->leaving, true);
}

static void stream_release(void *object)
{
    dgx_tcl_i2s_tx_t *output = object;
    atomic_store(&output->leaving, false);
    atomic_store(&output->busy, false);
    release_output(output);
}

esp_err_t extra_i2s_tx_hold(dgx_tcl_i2s_tx_t *output, extra_audio_sink_t *sink)
{
    bool idle = false;
    if (atomic_load(&output->closed) || !extra_audio_idle(&output->busy, &output->leaving) ||
        !atomic_compare_exchange_strong(&output->busy, &idle, true))
        return ESP_ERR_INVALID_STATE;
    atomic_fetch_add(&output->refs, 1);
    *sink = (extra_audio_sink_t){
        .output = output, .rate = output->rate, .channels = 2,
        .latency = EXTRA_AUDIO_DRIVER_FRAMES(output->rate, DMA_FRAMES * DMA_BUFFERS),
        .stops = stream_stops, .closed = stream_closed,
        .begin = stream_begin, .write = stream_write, .end = stream_end,
        .leave = stream_leave, .release = stream_release,
    };
    return ESP_OK;
}

dgx_tcl_status_t dgx_tcl_extra_i2s_tx_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_i2s_tx_commands, NULL);
}
