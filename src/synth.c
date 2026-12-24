#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fm_synth_mixer.h"
#include "io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "extra_synth_tcl.h"
#ifdef CONFIG_DGX_TCL_EXTRA_I2S_TX
#include "extra_i2s_tx_tcl.h"
#endif
#ifdef CONFIG_DGX_TCL_EXTRA_PWM_AUDIO
#include "extra_pwm_audio_tcl.h"
#endif

/* Frames a turn of the mixer's task: 16 ms at 16 kHz. The stream stops after QUIET_MS of silence, so a release or a
 * fade sounds to its end, and starts again with the next sound or music. */
enum { BLOCK_FRAMES = 256, QUIET_MS = 100 };
#if CONFIG_IDF_TARGET_LINUX
enum { TASK_STACK = 16384, TASK_PRIORITY = EXTRA_LINUX_TASK_PRIORITY };
#else
enum { TASK_STACK = 4096, TASK_PRIORITY = tskIDLE_PRIORITY + 5 };
#endif

const dgx_tcl_type_t dgx_tcl_sounds_blob_type = {.name = "sounds_blob"};

struct dgx_tcl_sounds {
    atomic_uint refs;   /* the script's and each mixer's */
    fm_synth_sounds_t sounds;
    uint8_t *copy;      /* the file read from a pack that is not mapped */
};

struct dgx_tcl_mixer {
    dgx_tcl_sounds_t *sounds;
    fm_synth_mixer_t mixer;
    extra_audio_sink_t sink;
    SemaphoreHandle_t wake;
    SemaphoreHandle_t guard; /* a sound asked for, a block made, everything silenced: one at a time */
    StaticSemaphore_t guard_buffer;
    atomic_uint asked;       /* the sounds and musics asked for */
    atomic_uint heard;       /* asked, as it was when all of them had gone out of the output */
    atomic_uint stops;       /* the stops of the output that have silenced the mixer; written under guard */
    atomic_bool closing;
    int16_t block[BLOCK_FRAMES * 2];
};

/* ---- the lock of every mixer: fm_synth_mixer_t takes a lock with no context, one for the program */

static StaticSemaphore_t lock_buffer;
static SemaphoreHandle_t lock_handle;
static portMUX_TYPE lock_init = portMUX_INITIALIZER_UNLOCKED;

static void synth_lock(bool take)
{
    if (take) xSemaphoreTake(lock_handle, portMAX_DELAY);
    else xSemaphoreGive(lock_handle);
}

static void lock_create(void)
{
    taskENTER_CRITICAL(&lock_init);
    if (!lock_handle) lock_handle = xSemaphoreCreateMutexStatic(&lock_buffer);
    taskEXIT_CRITICAL(&lock_init);
}

/* ---- sounds */

static void sounds_release(dgx_tcl_sounds_t *sounds)
{
    if (atomic_fetch_sub(&sounds->refs, 1) != 1) return;
    free(sounds->copy);
    free(sounds);
}

void dgx_tcl_sounds_free(dgx_tcl_sounds_t *sounds)
{
    sounds_release(sounds);
}

static esp_err_t sounds_of_pack(dgx_tcl_sounds_t *sounds, const dgx_romfs_t *pack, const char *path)
{
    dgx_romfs_file_t file;
    esp_err_t err = dgx_romfs_find(pack, path, &file);
    if (err != ESP_OK) return err;
    if (file.is_dir) return ESP_ERR_INVALID_ARG;
    const uint8_t *blob = dgx_romfs_data(pack, &file);
    /* the mixer reads the file where it lies, by 16 and 32 bits: a pack not mapped, or one aligned to less than 4,
     * gives a copy */
    if (!blob || ((uintptr_t)blob & 3)) {
        sounds->copy = malloc(file.size ? file.size : 1);
        if (!sounds->copy) return ESP_ERR_NO_MEM;
        err = dgx_romfs_read(pack, &file, 0, sounds->copy, file.size);
        if (err != ESP_OK) return err;
        blob = sounds->copy;
    }
    return fm_synth_sounds_open(&sounds->sounds, blob, file.size) ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
}

dgx_tcl_status_t dgx_tcl_synth_sounds_new(dgx_tcl_call_t *call, dgx_tcl_value_t source, dgx_tcl_str_t path)
{
    dgx_tcl_sounds_t *sounds = calloc(1, sizeof *sounds);
    if (!sounds) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&sounds->refs, 1);
    esp_err_t err;
    if (path.len) {
        const dgx_romfs_t *pack;
        if (extra_pack_of(call, source, &pack) != DGX_TCL_OK) {
            free(sounds);
            return DGX_TCL_ERROR;
        }
        err = sounds_of_pack(sounds, pack, path.text);
    } else {
        void *object;
        if (dgx_tcl_value_ref(call, source, &dgx_tcl_sounds_blob_type, &object) != DGX_TCL_OK) {
            free(sounds);
            return DGX_TCL_ERROR;
        }
        const dgx_tcl_sounds_blob_t *blob = object;
        err = fm_synth_sounds_open(&sounds->sounds, blob->data, blob->size) ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
    }
    if (err != ESP_OK) {
        sounds_release(sounds);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, sounds);
}

/* The names of one kind, a list; numbers for a file without names. */
static dgx_tcl_status_t names(dgx_tcl_call_t *call, const fm_synth_sounds_t *sounds, bool music)
{
    dgx_tcl_status_t status = dgx_tcl_return_str(call, "", 0);
    const int count = music ? sounds->musics : sounds->count;
    for (int i = 0; status == DGX_TCL_OK && i < count; ++i) {
        const char *name = fm_synth_sounds_name(sounds, i, music);
        status = name ? dgx_tcl_append_str(call, name, strlen(name)) : dgx_tcl_append_int(call, i);
    }
    return status;
}

dgx_tcl_status_t dgx_tcl_synth_sounds_sounds(dgx_tcl_call_t *call, dgx_tcl_sounds_t *self)
{
    return names(call, &self->sounds, false);
}

dgx_tcl_status_t dgx_tcl_synth_sounds_musics(dgx_tcl_call_t *call, dgx_tcl_sounds_t *self)
{
    return names(call, &self->sounds, true);
}

dgx_tcl_status_t dgx_tcl_extra_sounds_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_sounds_blob_t *blob)
{
    fm_synth_sounds_t check;
    if (!blob || !fm_synth_sounds_open(&check, blob->data, blob->size)) return DGX_TCL_ERROR;
    return dgx_tcl_ref_add(tcl, name, &dgx_tcl_sounds_blob_type, (void *)blob);
}

/* ---- the mixer and its task */

static bool sounding(fm_synth_mixer_t *mixer)
{
    return fm_synth_mixer_busy(mixer) || fm_synth_mixer_music_now(mixer) >= 0;
}

static void silence(fm_synth_mixer_t *mixer)
{
    fm_synth_mixer_stop(mixer, -1);
    fm_synth_mixer_music(mixer, -1, 0);
}

/* What sounds is silenced when the output was stopped since the last sound or music was asked for (asking() has seen to
 * the stops before it), or when it failed and nothing was asked for since: at is asked as it was then. A newer sound
 * stays. Returns how many were asked for. */
static unsigned settle(dgx_tcl_mixer_t *self, esp_err_t err, unsigned at)
{
    xSemaphoreTake(self->guard, portMAX_DELAY);
    const unsigned stops = self->sink.stops(self->sink.output), asked = atomic_load(&self->asked);
    if (stops != atomic_load(&self->stops) || (err != ESP_OK && err != ESP_ERR_NOT_FINISHED && asked == at)) {
        silence(&self->mixer);
        atomic_store(&self->stops, stops);
    }
    xSemaphoreGive(self->guard);
    return asked;
}

static void mixer_task(void *arg)
{
    dgx_tcl_mixer_t *self = arg;
    const extra_audio_sink_t *sink = &self->sink;
    /* the blocks of silence after which the last sound has gone out, and after which the stream stops */
    const unsigned out_blocks = (sink->latency + BLOCK_FRAMES - 1) / BLOCK_FRAMES;
    unsigned quiet_blocks = (sink->rate * QUIET_MS / 1000 + BLOCK_FRAMES - 1) / BLOCK_FRAMES;
    if (quiet_blocks < out_blocks) quiet_blocks = out_blocks;
    for (;;) {
        xSemaphoreTake(self->wake, portMAX_DELAY);
        if (atomic_load(&self->closing)) break;
        /* asked is counted after the sound is on its voice: what is counted here is heard, or sounds */
        unsigned asked = settle(self, ESP_OK, 0);
        if (!sounding(&self->mixer)) {
            atomic_store(&self->heard, asked);
            continue;
        }
        const unsigned stops = atomic_load(&self->stops);
        esp_err_t err = sink->begin(sink->output, stops);
        const bool begun = err == ESP_OK;
        unsigned quiet = 0;
        while (err == ESP_OK && quiet < quiet_blocks && !atomic_load(&self->closing)) {
            /* a sound asked for after a stop is for the next stream: no block of this one is made once it is stopped,
             * and none is asked for while a block is made */
            xSemaphoreTake(self->guard, portMAX_DELAY);
            const bool stopped = sink->stops(sink->output) != stops, sounds = sounding(&self->mixer);
            if (!stopped) {
                asked = atomic_load(&self->asked);
                fm_synth_mixer_fill(&self->mixer, self->block, BLOCK_FRAMES);
            }
            xSemaphoreGive(self->guard);
            err = stopped ? ESP_ERR_NOT_FINISHED : sink->write(sink->output, self->block, BLOCK_FRAMES);
            /* a block is silence when nothing sounded before it */
            quiet = sounds ? 0 : quiet + 1;
            if (err == ESP_OK && quiet >= out_blocks) atomic_store(&self->heard, asked);
        }
        if (begun) sink->end(sink->output);
        if (err != ESP_OK) {
            /* what is left, if anything, is taken up anew; the count of what was heard too, now that the output is quiet */
            settle(self, err, asked);
            xSemaphoreGive(self->wake);
        }
    }
    /* dgx_tcl_mixer_free() may still be giving wake */
    synth_lock(true);
    synth_lock(false);
    sink->release(sink->output);
    fm_synth_mixer_free(&self->mixer);
    sounds_release(self->sounds);
    vSemaphoreDelete(self->wake);
    free(self);
    vTaskDelete(NULL);
}

void dgx_tcl_mixer_free(dgx_tcl_mixer_t *self)
{
    /* the sounds are not read once this returns, so the program may free them after the interpreter: the task fills with
     * silence from here on, gives the output back and frees the mixer */
    fm_synth_mixer_free(&self->mixer);
    synth_lock(true);
    atomic_store(&self->closing, true);
    xSemaphoreGive(self->wake);
    synth_lock(false);
}

static esp_err_t hold_output(dgx_tcl_call_t *call, dgx_tcl_value_t output, int32_t rate, int32_t factor, bool linear,
    extra_audio_sink_t *sink)
{
    void *object;
#ifdef CONFIG_DGX_TCL_EXTRA_I2S_TX
    if (dgx_tcl_value_ref(call, output, &dgx_tcl_i2s_tx_i2s_tx_type, &object) == DGX_TCL_OK)
        return extra_i2s_tx_hold(object, sink);
#endif
#ifdef CONFIG_DGX_TCL_EXTRA_PWM_AUDIO
    if (dgx_tcl_value_ref(call, output, &dgx_tcl_pwm_audio_pwm_audio_type, &object) == DGX_TCL_OK)
        return extra_pwm_audio_hold(object, rate, factor, linear, sink);
#endif
    (void)object, (void)rate, (void)factor, (void)linear, (void)sink;
    return ESP_ERR_NOT_FOUND;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_new(dgx_tcl_call_t *call, dgx_tcl_sounds_t *sounds, dgx_tcl_value_t output,
    int32_t voices, int32_t rate, int32_t factor, bool linear)
{
    if (!sounds || voices < 1 || voices > 32) return extra_error(call, ESP_ERR_INVALID_ARG);
    lock_create();
    dgx_tcl_mixer_t *self = calloc(1, sizeof *self);
    if (!self) return extra_error(call, ESP_ERR_NO_MEM);
    esp_err_t err = hold_output(call, output, rate, factor, linear, &self->sink);
    if (err == ESP_ERR_NOT_FOUND) {
        free(self);
        return dgx_tcl_error_code(call, "-output is an i2s_tx or a pwm_audio", "ESP_ERR", "ESP_ERR_INVALID_ARG",
            ESP_ERR_INVALID_ARG);
    }
    if (err != ESP_OK) {
        free(self);
        return extra_error(call, err);
    }
    if (!fm_synth_mixer_init(&self->mixer, &sounds->sounds, voices, self->sink.rate, self->sink.channels)) {
        self->sink.release(self->sink.output);
        free(self);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    self->mixer.lock = synth_lock;
    self->sounds = sounds;
    atomic_fetch_add(&sounds->refs, 1);
    atomic_init(&self->closing, false);
    atomic_init(&self->asked, 0);
    atomic_init(&self->heard, 0);
    atomic_init(&self->stops, self->sink.stops(self->sink.output));
    self->guard = xSemaphoreCreateMutexStatic(&self->guard_buffer);
    self->wake = xSemaphoreCreateBinary();
    if (!self->wake || xTaskCreate(mixer_task, "tcl_mixer", TASK_STACK, self, TASK_PRIORITY, NULL) != pdPASS) {
        if (self->wake) vSemaphoreDelete(self->wake);
        fm_synth_mixer_free(&self->mixer);
        sounds_release(sounds);
        self->sink.release(self->sink.output);
        free(self);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    return dgx_tcl_return_instance(call, self);
}

/* A sound or a music by its name, or by its number; -1 for none, and the error said. */
static int number_of(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, dgx_tcl_str_t word, bool music)
{
    const fm_synth_sounds_t *sounds = &self->sounds->sounds;
    const int count = music ? sounds->musics : sounds->count;
    int number = -1;
    if (word.len && word.len < 6 && strspn(word.text, "0123456789") == word.len) {
        number = atoi(word.text);
        if (number >= count) number = -1;
    } else if (!memchr(word.text, '\0', word.len)) {
        number = fm_synth_sounds_find(sounds, word.text, music);
    }
    if (number < 0) {
        char message[96];
        snprintf(message, sizeof message, "no %s \"%.*s\" in the sounds", music ? "music" : "sound",
            (int)(word.len > 48 ? 48 : word.len), word.text);
        dgx_tcl_error_code(call, message, "ESP_ERR", "ESP_ERR_NOT_FOUND", ESP_ERR_NOT_FOUND);
    }
    return number;
}

/* Before a sound or a music goes to the mixer: false when the output is destroyed. What sounded before a stop of the
 * output is silenced here, so that the new sound is not taken for one of before it. asked() follows. */
static bool asking(dgx_tcl_mixer_t *self)
{
    const extra_audio_sink_t *sink = &self->sink;
    if (sink->closed(sink->output)) return false;
    xSemaphoreTake(self->guard, portMAX_DELAY);
    const unsigned stops = sink->stops(sink->output);
    if (stops != atomic_load(&self->stops)) {
        silence(&self->mixer);
        atomic_store(&self->stops, stops);
    }
    return true;
}

static void asked(dgx_tcl_mixer_t *self)
{
    atomic_fetch_add(&self->asked, 1);
    xSemaphoreGive(self->guard);
    xSemaphoreGive(self->wake);
}

dgx_tcl_status_t dgx_tcl_synth_mixer_play(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, dgx_tcl_str_t sound,
    int32_t volume, int32_t pan)
{
    if (volume < 0 || volume > 255 || pan < -127 || pan > 127) return extra_error(call, ESP_ERR_INVALID_ARG);
    const int number = number_of(call, self, sound, false);
    if (number < 0) return DGX_TCL_ERROR;
    if (!asking(self)) return extra_error(call, ESP_ERR_INVALID_STATE);
    const int voice = fm_synth_mixer_play(&self->mixer, number, (uint8_t)volume, (int8_t)pan);
    asked(self);
    return dgx_tcl_return_int(call, voice);
}

dgx_tcl_status_t dgx_tcl_synth_mixer_stop(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, dgx_tcl_str_t sound)
{
    int number = -1;
    if (sound.len && (number = number_of(call, self, sound, false)) < 0) return DGX_TCL_ERROR;
    fm_synth_mixer_stop(&self->mixer, number);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_music(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, dgx_tcl_str_t music,
    int32_t fade)
{
    if (fade < 0 || fade > 65535) return extra_error(call, ESP_ERR_INVALID_ARG);
    int number = -1;
    if (music.len && (number = number_of(call, self, music, true)) < 0) return DGX_TCL_ERROR;
    if (!asking(self)) return extra_error(call, ESP_ERR_INVALID_STATE);
    const bool plays = fm_synth_mixer_music(&self->mixer, number, (uint32_t)fade);
    asked(self);
    return dgx_tcl_return_bool(call, plays);
}

dgx_tcl_status_t dgx_tcl_synth_mixer_playing(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self)
{
    const int number = fm_synth_mixer_music_now(&self->mixer);
    if (number < 0) return dgx_tcl_return_str(call, "", 0);
    const char *name = fm_synth_sounds_name(&self->sounds->sounds, number, true);
    return name ? dgx_tcl_return_str(call, name, strlen(name)) : dgx_tcl_return_int(call, number);
}

dgx_tcl_status_t dgx_tcl_synth_mixer_busy(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self)
{
    return dgx_tcl_return_bool(call, fm_synth_mixer_busy(&self->mixer));
}

static bool volume_ok(int32_t value)
{
    return value >= 0 && value <= 255;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_volume(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, int32_t value)
{
    if (!volume_ok(value)) return extra_error(call, ESP_ERR_INVALID_ARG);
    fm_synth_mixer_volume(&self->mixer, (uint8_t)value);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_effects_volume(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, int32_t value)
{
    if (!volume_ok(value)) return extra_error(call, ESP_ERR_INVALID_ARG);
    fm_synth_mixer_effects_volume(&self->mixer, (uint8_t)value);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_music_volume(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, int32_t value)
{
    if (!volume_ok(value)) return extra_error(call, ESP_ERR_INVALID_ARG);
    fm_synth_mixer_music_volume(&self->mixer, (uint8_t)value);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_music_level(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, int32_t percent,
    int32_t time)
{
    if (percent < 0 || percent > 100 || time < 0 || time > 65535) return extra_error(call, ESP_ERR_INVALID_ARG);
    fm_synth_mixer_music_level(&self->mixer, percent, (uint32_t)time);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_synth_mixer_wait(dgx_tcl_call_t *call, dgx_tcl_mixer_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("mixer wait requires a script that can wait"));
        if (timeout) {
            deadline = malloc(sizeof *deadline);
            if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
            *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
            call->state = (uintptr_t)deadline;
        }
    }
    const bool quiet = atomic_load(&self->heard) == atomic_load(&self->asked);
    if (!quiet && deadline && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 10);
    free(deadline);
    call->state = 0;
    return dgx_tcl_return_bool(call, quiet);
}

dgx_tcl_status_t dgx_tcl_extra_synth_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_synth_commands, NULL);
}
