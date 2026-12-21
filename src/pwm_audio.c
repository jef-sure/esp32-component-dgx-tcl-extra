#include <stdlib.h>
#include <string.h>

#include "driver/gptimer.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/ledc_ll.h"
#include "io.h"
#include "pcm.h"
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
    atomic_bool stopping;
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
#if ESP_IDF_VERSION_MAJOR >= 6
    ledc_dev_t *hw = LEDC_LL_GET_HW(0);
#else
    ledc_dev_t *hw = LEDC_LL_GET_HW();
#endif
    ledc_ll_set_duty_int_part(hw, LEDC_LOW_SPEED_MODE, channel, duty);
    ledc_ll_set_sig_out_en(hw, LEDC_LOW_SPEED_MODE, channel, true);
    ledc_ll_set_duty_start(hw, LEDC_LOW_SPEED_MODE, channel);
    ledc_ll_ls_channel_update(hw, LEDC_LOW_SPEED_MODE, channel);
}

static bool IRAM_ATTR audio_tick(gptimer_handle_t timer, const gptimer_alarm_event_data_t *event, void *arg)
{
    dgx_tcl_pwm_audio_t *output = arg;
    unsigned read = atomic_load_explicit(&output->read_pos, memory_order_relaxed);
    unsigned write = atomic_load_explicit(&output->write_pos, memory_order_acquire);
    if (atomic_load(&output->stopping)) {
        set_sample(output->channel, 128);
        atomic_store(&output->done, true);
    } else if (read != write) {
        set_sample(output->channel, output->ring[read % AUDIO_RING]);
        atomic_store_explicit(&output->read_pos, read + 1, memory_order_release);
    } else {
        set_sample(output->channel, 128);
        if (read == output->total) atomic_store(&output->done, true);
        else atomic_store(&output->underrun, true);
    }
    return false;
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
    atomic_init(&output->stopping, false);
    atomic_init(&output->done, false);
    atomic_init(&output->underrun, false);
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
    uint32_t resolution;
    esp_err_t err = gptimer_get_resolution(output->timer, &resolution);
    if (err != ESP_OK) return err;
    unsigned rate = clip->pcm.rate * clip->factor;
    const gptimer_alarm_config_t alarm = {
        .alarm_count = (resolution + rate / 2) / rate,
        .reload_count = 0, .flags.auto_reload_on_alarm = true,
    };
    err = gptimer_set_raw_count(output->timer, 0);
    if (err == ESP_OK) err = gptimer_set_alarm_action(output->timer, &alarm);
    if (err == ESP_OK) err = gptimer_start(output->timer);
    if (err != ESP_OK) return err;
    while (!stopped(job) && !atomic_load(&output->done) && !atomic_load(&output->underrun)) {
        fill_ring(output, clip, frames, total);
        vTaskDelay(1);
    }
    err = gptimer_stop(output->timer);
    /* gptimer_stop() does not wait for an alarm interrupt already running
     * on the other core. Let it finish before the output is silenced, or it
     * re-enables the signal; the object may also be freed right after. */
    vTaskDelay(1);
    ledc_stop(LEDC_LOW_SPEED_MODE, output->channel, 0);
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
    if (atomic_load(&output->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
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
    dgx_tcl_value_t sample, int32_t factor, bool linear)
{
    if (call->entry) return extra_io_resume(call);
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
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_pwm_audio_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_pwm_audio_commands, NULL);
}
