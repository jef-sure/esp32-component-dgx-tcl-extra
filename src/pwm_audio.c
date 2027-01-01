#include <stdlib.h>
#include <string.h>

#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_ipc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/ledc_ll.h"
#include "audio.h"
#include "io.h"
#include "pwm_priv.h"
#include "extra_pwm_audio_tcl.h"

enum { AUDIO_RING = 2048, TIMER_HZ = 8000000 };

struct dgx_tcl_pwm_audio {
    dgx_tcl_pwm_t *pwm;
    extra_io_worker_t *worker;
    gptimer_handle_t timer;
    ledc_channel_t channel;
    uint32_t carrier;
    bool enabled;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool leaving; /* the one that holds it is destroyed and gives it back in a moment */
    atomic_bool stopping;
    atomic_bool closed;  /* the script destroyed it */
    atomic_uint stops;   /* the stops, the destruction one of them: a stream ends when there is one more */
    atomic_bool stream;  /* the mixer's: an empty ring keeps the last level, nothing ends here */
    atomic_bool ticking; /* a tick may write the duty and the ring's position */
    atomic_int core;     /* the one the ticks come on, -1 before the first */
    unsigned total;
    atomic_bool done;
    atomic_bool underrun;
    atomic_uint read_pos;
    atomic_uint write_pos;
    uint8_t ring[AUDIO_RING];
};

typedef struct {
    dgx_tcl_pcm_t pcm;
    unsigned factor;
    bool linear;
} audio_clip_t;

/* The channel is allocated by pwm and owned exclusively by this player.
 * Update the duty registers directly because ledc_set_duty is not an ISR API. */
static void IRAM_ATTR set_sample(ledc_channel_t channel, uint8_t duty)
{
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
    ledc_dev_t *hw = LEDC_LL_GET_HW(0);
#else
    ledc_dev_t *hw = LEDC_LL_GET_HW();
#endif
    ledc_ll_set_duty_int_part(hw, LEDC_LOW_SPEED_MODE, channel, duty);
    ledc_ll_set_sig_out_en(hw, LEDC_LOW_SPEED_MODE, channel, true);
    ledc_ll_set_duty_start(hw, LEDC_LOW_SPEED_MODE, channel);
    ledc_ll_ls_channel_update(hw, LEDC_LOW_SPEED_MODE, channel);
}

static void IRAM_ATTR tick(dgx_tcl_pwm_audio_t *output)
{
    unsigned read = atomic_load_explicit(&output->read_pos, memory_order_relaxed);
    unsigned write = atomic_load_explicit(&output->write_pos, memory_order_acquire);
    const bool stream = atomic_load_explicit(&output->stream, memory_order_relaxed);
    if (!stream && atomic_load(&output->stopping)) {
        set_sample(output->channel, 128);
        atomic_store(&output->done, true);
    } else if (read != write) {
        set_sample(output->channel, output->ring[read % AUDIO_RING]);
        atomic_store_explicit(&output->read_pos, read + 1, memory_order_release);
    } else if (!stream) {
        set_sample(output->channel, 128);
        if (read == output->total) atomic_store(&output->done, true);
        else atomic_store(&output->underrun, true);
    }
}

static bool IRAM_ATTR audio_tick(gptimer_handle_t timer, const gptimer_alarm_event_data_t *event, void *arg)
{
    dgx_tcl_pwm_audio_t *output = arg;
    atomic_store_explicit(&output->core, xPortGetCoreID(), memory_order_relaxed);
    if (atomic_load(&output->ticking)) tick(output);
    return false;
}

/* The timer is started and stopped on the core its interrupt comes on, where neither passes the other. The driver's
 * interrupt writes the timer's register under another lock than gptimer_start() and gptimer_stop() do (ESP-IDF 5.5 to
 * 6.1), so from the other core one of the two writes is lost now and then: a timer started stands still, one stopped
 * goes on. */
static void on_tick_core(dgx_tcl_pwm_audio_t *output, void (*call)(void *arg), void *arg)
{
#if CONFIG_ESP_IPC_ENABLE
    const int core = atomic_load(&output->core);
    if (core >= 0 && esp_ipc_call_blocking(core, call, arg) == ESP_OK) return;
#endif
    call(arg);
}

typedef struct {
    dgx_tcl_pwm_audio_t *output;
    gptimer_alarm_config_t alarm;
    esp_err_t err;
} timer_call_t;

static void start_timer(void *arg)
{
    timer_call_t *call = arg;
    gptimer_handle_t timer = call->output->timer;
    call->err = gptimer_set_raw_count(timer, 0);
    if (call->err == ESP_OK) call->err = gptimer_set_alarm_action(timer, &call->alarm);
    if (call->err != ESP_OK) return;
    atomic_store(&call->output->ticking, true);
    call->err = gptimer_start(timer);
    if (call->err != ESP_OK) atomic_store(&call->output->ticking, false);
}

static void stop_timer(void *arg)
{
    timer_call_t *call = arg;
    call->err = gptimer_stop(call->output->timer);
    atomic_store(&call->output->ticking, false);
}

/* Ticks at a rate, from the ring as it is now. */
static esp_err_t start_ticks(dgx_tcl_pwm_audio_t *output, unsigned rate)
{
    uint32_t resolution;
    esp_err_t err = gptimer_get_resolution(output->timer, &resolution);
    if (err != ESP_OK) return err;
    timer_call_t call = {
        .output = output,
        .alarm = {.alarm_count = (resolution + rate / 2) / rate, .flags.auto_reload_on_alarm = true},
    };
    on_tick_core(output, start_timer, &call);
    return call.err;
}

/* No more ticks, not one still at work, and the output quiet. */
static esp_err_t stop_ticks(dgx_tcl_pwm_audio_t *output)
{
    /* The first tick, some 100 us after the start, tells the core. A timer whose tick has not come in 100 ms gives none
     * that could pass the stop. */
    for (TickType_t waited = 0; atomic_load(&output->core) < 0 && waited <= pdMS_TO_TICKS(100); ++waited) vTaskDelay(1);
    timer_call_t call = {.output = output};
    on_tick_core(output, stop_timer, &call);
    ledc_stop(LEDC_LOW_SPEED_MODE, output->channel, 0);
    return call.err;
}

static void release_output(dgx_tcl_pwm_audio_t *output)
{
    if (atomic_fetch_sub(&output->refs, 1) != 1) return;
    if (output->timer) {
        if (output->enabled) gptimer_disable(output->timer);
        gptimer_del_timer(output->timer);
    }
    if (output->pwm) dgx_tcl_pwm_free(output->pwm);
    if (output->worker) extra_io_release(output->worker);
    free(output);
}

void dgx_tcl_pwm_audio_free(dgx_tcl_pwm_audio_t *output)
{
    atomic_store(&output->closed, true);
    atomic_fetch_add(&output->stops, 1);
    atomic_store(&output->stopping, true);
    release_output(output);
}

dgx_tcl_status_t dgx_tcl_pwm_audio_pwm_audio_new(dgx_tcl_call_t *call, int32_t pin, int32_t carrier,
    int32_t channel, int32_t timer)
{
    if (carrier <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_pwm_audio_t *output = heap_caps_calloc(1, sizeof *output, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!output) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&output->refs, 1);
    atomic_init(&output->busy, false);
    atomic_init(&output->leaving, false);
    atomic_init(&output->stopping, false);
    atomic_init(&output->done, false);
    atomic_init(&output->underrun, false);
    atomic_init(&output->closed, false);
    atomic_init(&output->stops, 0);
    atomic_init(&output->ticking, false);
    atomic_init(&output->core, -1);
    atomic_init(&output->stream, false);
    atomic_init(&output->read_pos, 0);
    atomic_init(&output->write_pos, 0);
    output->carrier = carrier;
    esp_err_t err = extra_pwm_open(&output->pwm, pin, channel, timer, carrier, 8, 0);
    if (err == ESP_OK) {
        output->channel = extra_pwm_channel(output->pwm);
        const gptimer_config_t config = {.clk_src = GPTIMER_CLK_SRC_DEFAULT, .direction = GPTIMER_COUNT_UP, .resolution_hz = TIMER_HZ};
        err = gptimer_new_timer(&config, &output->timer);
    }
    if (err == ESP_OK) {
        const gptimer_event_callbacks_t callbacks = {.on_alarm = audio_tick};
        err = gptimer_register_event_callbacks(output->timer, &callbacks, output);
    }
    if (err == ESP_OK) {
        err = gptimer_enable(output->timer);
        output->enabled = err == ESP_OK;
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

static int32_t mono_sample(const dgx_tcl_pcm_t *pcm, size_t frame)
{
    int32_t left = extra_pcm_sample(pcm, frame, 0);
    return pcm->channels == 1 ? left : (left + extra_pcm_sample(pcm, frame, 1)) / 2;
}

static uint8_t duty_at(const audio_clip_t *clip, size_t frames, size_t index)
{
    size_t frame = index / clip->factor;
    int32_t sample = mono_sample(&clip->pcm, frame);
    if (clip->linear && frame + 1 < frames) {
        int32_t next = mono_sample(&clip->pcm, frame + 1);
        sample += (next - sample) * (int32_t)(index % clip->factor) / (int32_t)clip->factor;
    }
    return (uint32_t)(sample + 32768) >> 8;
}

static void fill_ring(dgx_tcl_pwm_audio_t *output, const audio_clip_t *clip, size_t frames, size_t total)
{
    unsigned write = atomic_load_explicit(&output->write_pos, memory_order_relaxed);
    unsigned read = atomic_load_explicit(&output->read_pos, memory_order_acquire);
    while (write < total && write - read < AUDIO_RING) {
        output->ring[write % AUDIO_RING] = duty_at(clip, frames, write);
        ++write;
    }
    atomic_store_explicit(&output->write_pos, write, memory_order_release);
}

static bool stopped(extra_io_job_t *job)
{
    dgx_tcl_pwm_audio_t *output = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&output->stopping);
}

static esp_err_t run_play(extra_io_job_t *job)
{
    dgx_tcl_pwm_audio_t *output = job->object;
    const audio_clip_t *clip = (const audio_clip_t *)job->data;
    if (stopped(job)) return ESP_ERR_INVALID_STATE;
    size_t frames = extra_pcm_frames(&clip->pcm), total = frames * clip->factor;
    atomic_store(&output->read_pos, 0);
    atomic_store(&output->write_pos, 0);
    output->total = total;
    atomic_store(&output->done, false);
    atomic_store(&output->underrun, false);
    fill_ring(output, clip, frames, total);
    esp_err_t err = start_ticks(output, clip->pcm.rate * clip->factor);
    if (err != ESP_OK) return err;
    while (!stopped(job) && !atomic_load(&output->done) && !atomic_load(&output->underrun)) {
        fill_ring(output, clip, frames, total);
        vTaskDelay(1);
    }
    err = stop_ticks(output);
    if (stopped(job)) return ESP_ERR_INVALID_STATE;
    if (atomic_load(&output->underrun)) return ESP_ERR_TIMEOUT;
    job->argument = frames;
    return err;
}

static void release_job(void *object)
{
    dgx_tcl_pwm_audio_t *output = object;
    atomic_store(&output->busy, false);
    release_output(output);
}

static dgx_tcl_status_t play_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_int(call, job->argument);
}

static dgx_tcl_status_t start_play(dgx_tcl_call_t *call, dgx_tcl_pwm_audio_t *output, const dgx_tcl_pcm_t *pcm,
    int32_t factor, bool linear, bool copy)
{
    if (!extra_pcm_valid(pcm) || factor < 1 || factor > 8 || pcm->rate > 64000u / factor ||
        pcm->rate * factor > output->carrier / 2 || extra_pcm_frames(pcm) > INT32_MAX / factor)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!pcm->size) return dgx_tcl_return_int(call, 0);
    if (!extra_audio_idle(&output->busy, &output->leaving)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("PWM audio requires a script that can wait"));
    if (copy && pcm->size > SIZE_MAX - sizeof(audio_clip_t)) return extra_error(call, ESP_ERR_INVALID_SIZE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(audio_clip_t) + (copy ? pcm->size : 0), 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    audio_clip_t *clip = (audio_clip_t *)job->data;
    clip->pcm = *pcm;
    clip->factor = factor;
    clip->linear = linear;
    if (copy) {
        memcpy(job->data + sizeof *clip, pcm->data, pcm->size);
        clip->pcm.data = job->data + sizeof *clip;
    }
    atomic_store(&output->busy, true);
    atomic_store(&output->stopping, false);
    atomic_fetch_add(&output->refs, 1);
    job->object = output;
    job->run = run_play;
    job->release = release_job;
    job->result = play_result;
    return extra_io_submit(call, output->worker, job);
}

dgx_tcl_status_t dgx_tcl_pwm_audio_pwm_audio_write(dgx_tcl_call_t *call, dgx_tcl_pwm_audio_t *self,
    dgx_tcl_bytes_t data, int32_t rate, int32_t bits, int32_t channels, int32_t factor, bool linear)
{
    if (call->entry) return extra_io_resume(call);
    if (rate <= 0 || (bits != 8 && bits != 16) || (channels != 1 && channels != 2)) return extra_error(call, ESP_ERR_INVALID_ARG);
    const dgx_tcl_pcm_t pcm = {.data = data.data, .size = data.len, .rate = rate, .bits = bits, .channels = channels};
    return start_play(call, self, &pcm, factor, linear, true);
}

dgx_tcl_status_t dgx_tcl_pwm_audio_pwm_audio_play(dgx_tcl_call_t *call, dgx_tcl_pwm_audio_t *self,
    dgx_tcl_value_t sample, dgx_tcl_str_t path, int32_t factor, bool linear)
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
        dgx_tcl_status_t status = start_play(call, self, &pcm, factor, linear, copy != NULL);
        free(copy);
        return status;
    }
    void *pcm;
    if (dgx_tcl_value_ref(call, sample, &dgx_tcl_pcm_type, &pcm) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return start_play(call, self, pcm, factor, linear, false);
}

dgx_tcl_status_t dgx_tcl_pwm_audio_pwm_audio_busy(dgx_tcl_call_t *call, dgx_tcl_pwm_audio_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->busy));
}

dgx_tcl_status_t dgx_tcl_pwm_audio_pwm_audio_stop(dgx_tcl_call_t *call, dgx_tcl_pwm_audio_t *self)
{
    atomic_store(&self->stopping, true);
    atomic_fetch_add(&self->stops, 1);
    return DGX_TCL_OK;
}

/* ---- a stream for the mixer: mono frames at a rate, each sent factor times, while the output is held */

enum { RAMP_MS = 5 };
/* The duty of the output while nothing uses it: a pin is low. On the computer that is the middle, silence, and a line from
 * 0 would be a click. */
#if CONFIG_IDF_TARGET_LINUX
enum { IDLE_DUTY = 128 };
#else
enum { IDLE_DUTY = 0 };
#endif

typedef struct {
    dgx_tcl_pwm_audio_t *output;
    uint32_t rate;
    unsigned factor;
    bool linear;
    unsigned stops; /* of the output when the stream began: one more ends it */
    int32_t last; /* the frame before, which a line starts from */
    uint8_t level; /* the last duty written */
} pwm_stream_t;

static bool stream_stopped(const pwm_stream_t *stream)
{
    return atomic_load(&stream->output->stops) != stream->stops;
}

/* A duty into the ring, waiting for room; false once the output was stopped. */
static bool put_duty(pwm_stream_t *stream, uint8_t duty)
{
    dgx_tcl_pwm_audio_t *output = stream->output;
    if (stream_stopped(stream)) return false;
    unsigned write = atomic_load_explicit(&output->write_pos, memory_order_relaxed);
    while (write - atomic_load_explicit(&output->read_pos, memory_order_acquire) >= AUDIO_RING) {
        vTaskDelay(1);
        if (stream_stopped(stream)) return false;
    }
    output->ring[write % AUDIO_RING] = duty;
    atomic_store_explicit(&output->write_pos, write + 1, memory_order_release);
    return true;
}

/* From the level now to another over RAMP_MS: the step between the idle duty and the middle is no click. */
static bool ramp(pwm_stream_t *stream, uint8_t to)
{
    const unsigned steps = stream->rate * stream->factor / (1000 / RAMP_MS);
    const int from = stream->level;
    for (unsigned i = 1; i <= steps; ++i)
        if (!put_duty(stream, (uint8_t)(from + (to - from) * (int)i / (int)steps))) return false;
    stream->level = to;
    return true;
}

static unsigned stream_stops(void *object)
{
    return atomic_load(&((pwm_stream_t *)object)->output->stops);
}

static bool stream_closed(void *object)
{
    return atomic_load(&((pwm_stream_t *)object)->output->closed);
}

static void stream_end(void *object);

static esp_err_t stream_begin(void *object, unsigned stops)
{
    pwm_stream_t *stream = object;
    dgx_tcl_pwm_audio_t *output = stream->output;
    stream->stops = stops;
    if (stream_stopped(stream)) return ESP_ERR_NOT_FINISHED;
    atomic_store(&output->read_pos, 0);
    atomic_store(&output->write_pos, 0);
    atomic_store(&output->stream, true);
    stream->level = IDLE_DUTY;
    stream->last = 0;
    set_sample(output->channel, IDLE_DUTY);
#if CONFIG_IDF_TARGET_LINUX
    /* the sound of the computer takes up to half of the ring at a time: it starts full, of silence, and stays ahead */
    for (unsigned i = 0; i < AUDIO_RING; ++i)
        if (!put_duty(stream, IDLE_DUTY)) break;
#endif
    esp_err_t err = start_ticks(output, stream->rate * stream->factor);
    if (err != ESP_OK) {
        ledc_stop(LEDC_LOW_SPEED_MODE, output->channel, 0);
        atomic_store(&output->stream, false);
    } else if (!ramp(stream, 128)) {
        stream_end(stream);
        err = ESP_ERR_NOT_FINISHED;
    }
    return err;
}

static esp_err_t stream_write(void *object, const int16_t *samples, size_t frames)
{
    pwm_stream_t *stream = object;
    for (size_t f = 0; f < frames; ++f) {
        const int32_t sample = samples[f];
        for (unsigned i = 1; i <= stream->factor; ++i) {
            int32_t value = sample;
            if (stream->linear) value = stream->last + (sample - stream->last) * (int32_t)i / (int32_t)stream->factor;
            stream->level = (uint32_t)(value + 32768) >> 8;
            if (!put_duty(stream, stream->level)) return ESP_ERR_NOT_FINISHED;
        }
        stream->last = sample;
    }
    return ESP_OK;
}

static void stream_end(void *object)
{
    pwm_stream_t *stream = object;
    dgx_tcl_pwm_audio_t *output = stream->output;
    if (ramp(stream, IDLE_DUTY)) {
        while (!stream_stopped(stream) && atomic_load(&output->read_pos) != atomic_load(&output->write_pos)) vTaskDelay(1);
    }
    stop_ticks(output);
    atomic_store(&output->stream, false);
}

static void stream_leave(void *object)
{
    atomic_store(&((pwm_stream_t *)object)->output->leaving, true);
}

static void stream_release(void *object)
{
    pwm_stream_t *stream = object;
    dgx_tcl_pwm_audio_t *output = stream->output;
    atomic_store(&output->leaving, false);
    free(stream);
    atomic_store(&output->busy, false);
    release_output(output);
}

esp_err_t extra_pwm_audio_hold(dgx_tcl_pwm_audio_t *output, uint32_t rate, unsigned factor, bool linear,
    extra_audio_sink_t *sink)
{
    if (rate < 8000 || factor < 1 || factor > 8 || rate > 64000u / factor || rate * factor > output->carrier / 2)
        return ESP_ERR_INVALID_ARG;
    pwm_stream_t *stream = calloc(1, sizeof *stream);
    if (!stream) return ESP_ERR_NO_MEM;
    bool idle = false;
    if (atomic_load(&output->closed) || !extra_audio_idle(&output->busy, &output->leaving) ||
        !atomic_compare_exchange_strong(&output->busy, &idle, true)) {
        free(stream);
        return ESP_ERR_INVALID_STATE;
    }
    atomic_fetch_add(&output->refs, 1);
    *stream = (pwm_stream_t){.output = output, .rate = rate, .factor = factor, .linear = linear};
    *sink = (extra_audio_sink_t){
        .output = stream, .rate = rate, .channels = 1, .latency = AUDIO_RING / factor + 2 + EXTRA_AUDIO_DRIVER_FRAMES(rate, 0),
        .stops = stream_stops, .closed = stream_closed,
        .begin = stream_begin, .write = stream_write, .end = stream_end,
        .leave = stream_leave, .release = stream_release,
    };
    return ESP_OK;
}

dgx_tcl_status_t dgx_tcl_extra_pwm_audio_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_pwm_audio_commands, NULL);
}
