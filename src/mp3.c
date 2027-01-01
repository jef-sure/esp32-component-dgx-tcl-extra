/* MP3 from a pack of files or from the network to an output of sound. A task of the player decodes; while it plays from
 * the network, a second task receives, so a pause of the network is bridged by what has been received ahead. */
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "extra_mp3_tcl.h"
#include "io.h"
#include "mp3_decoder.h"
#include "mp3_track.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifdef CONFIG_DGX_TCL_EXTRA_SYNTH
#include "extra_synth_tcl.h"
#endif

/* FRAMES: what is decoded and written at a time. START_BYTES: as much is received before a stream sounds, and again
 * after it has run dry, or half of the buffer when that is less. LOOK_BYTES: where the first frame is looked for. */
enum { CHUNK = 1024, FRAMES = 256, START_BYTES = 16384, LOOK_BYTES = 65536 };
#if CONFIG_IDF_TARGET_LINUX
enum { TASK_STACK = 16384, TASK_PRIORITY = EXTRA_LINUX_TASK_PRIORITY };
#else
/* below the mixer's, which must not wait for a frame being decoded */
enum { TASK_STACK = 3072, TASK_PRIORITY = tskIDLE_PRIORITY + 4 };
#endif

struct dgx_tcl_mp3_player {
    dgx_tcl_t *tcl;
    extra_audio_sink_t sink;
    size_t buffer;
    char *ca;
    bool notify;
    atomic_bool closing;
    atomic_uint volume;
    SemaphoreHandle_t wake;
    extra_mp3_track_t *track; /* the last one asked for, NULL before it; this and next are under the lock */
    extra_mp3_track_t *next;  /* for the task */
    bool sounding;            /* the task has the output; under the lock */
};

/* What the task needs while it plays. */
typedef struct {
    extra_mp3_decoder_t *decoder;
    uint8_t bytes[CHUNK];
    int16_t decoded[FRAMES * 2];
    int16_t block[FRAMES * 2]; /* at the rate of the output */
    size_t ready;              /* frames in block */
    uint32_t rate;             /* of the MP3 */
    /* the way between two samples of the MP3, or what is left of the sample being averaged, in parts of a sample */
    uint32_t place;
    int32_t last[2], sum[2];
} work_t;

/* ---- one lock for every player: dgx_tcl_mp3_player_free() gives it back after the task may have freed the player */

static StaticSemaphore_t lock_buffer;
static SemaphoreHandle_t lock_handle;
static portMUX_TYPE lock_init = portMUX_INITIALIZER_UNLOCKED;

static void lock_create(void)
{
    taskENTER_CRITICAL(&lock_init);
    if (!lock_handle) lock_handle = xSemaphoreCreateMutexStatic(&lock_buffer);
    taskEXIT_CRITICAL(&lock_init);
}

static void lock(void)
{
    xSemaphoreTake(lock_handle, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(lock_handle);
}

void extra_mp3_track_release(extra_mp3_track_t *track)
{
    if (!track || atomic_fetch_sub(&track->refs, 1) != 1) return;
    while (track->titles) {
        extra_mp3_title_t *title = track->titles;
        track->titles = title->next;
        free(title);
    }
    if (track->stream) vStreamBufferDelete(track->stream);
    free(track->storage);
    free(track->copy);
    free(track->url);
    free(track);
}

static extra_mp3_track_t *track_keep(extra_mp3_track_t *track)
{
    if (track) atomic_fetch_add(&track->refs, 1);
    return track;
}

/* ---- the samples: from the rate of the MP3 to that of the output */

static esp_err_t write_block(dgx_tcl_mp3_player_t *self, work_t *work)
{
    const size_t frames = work->ready;
    work->ready = 0;
    return frames ? self->sink.write(self->sink.output, work->block, frames) : ESP_OK;
}

static esp_err_t put(dgx_tcl_mp3_player_t *self, work_t *work, const int32_t sample[2])
{
    const unsigned channels = self->sink.channels;
    for (unsigned c = 0; c < channels; ++c) work->block[work->ready * channels + c] = sample[c];
    return ++work->ready == FRAMES ? write_block(self, work) : ESP_OK;
}

static void rate_set(work_t *work, uint32_t rate)
{
    work->rate = rate;
    work->place = 0;
    memset(work->last, 0, sizeof work->last);
    memset(work->sum, 0, sizeof work->sum);
}

/* To a higher rate by straight lines, to a lower one by the mean of the samples that fall on one of the output. A
 * sample of the MP3 is as many parts as the rate of the output, one of the output as many as the rate of the MP3, so
 * nothing is rounded and the two never part. */
static esp_err_t resample(dgx_tcl_mp3_player_t *self, work_t *work, size_t frames)
{
    const unsigned channels = self->sink.channels;
    const int32_t in = work->rate, out = self->sink.rate, volume = atomic_load(&self->volume);
    esp_err_t err = ESP_OK;
    for (size_t f = 0; err == ESP_OK && f < frames; ++f) {
        int32_t now[2] = {0}, made[2] = {0};
        for (unsigned c = 0; c < channels; ++c) now[c] = work->decoded[f * channels + c] * volume / 255;
        if (in == out) {
            err = put(self, work, now);
        } else if (in < out) {
            for (; err == ESP_OK && work->place < (uint32_t)out; work->place += in) {
                for (unsigned c = 0; c < channels; ++c)
                    made[c] = work->last[c] + (int32_t)((int64_t)(now[c] - work->last[c]) * work->place / out);
                err = put(self, work, made);
            }
            work->place -= out;
            for (unsigned c = 0; c < channels; ++c) work->last[c] = now[c];
        } else {
            /* place: the parts of the sample of the output already summed; a sample of the MP3 ends at most one */
            const int32_t room = in - (int32_t)work->place, take = room < out ? room : out;
            for (unsigned c = 0; c < channels; ++c) work->sum[c] += now[c] * take;
            work->place += take;
            if (work->place == (uint32_t)in) {
                for (unsigned c = 0; c < channels; ++c) {
                    made[c] = work->sum[c] / in;
                    work->sum[c] = now[c] * (out - take);
                }
                work->place = out - take;
                err = put(self, work, made);
            }
        }
    }
    return err;
}

/* ---- the bytes */

typedef enum { BYTES, NOTHING_YET, THE_END } bytes_t;

/* The titles whose place in the stream has come go to the script. */
static void titles_due(dgx_tcl_mp3_player_t *self, extra_mp3_track_t *track)
{
    lock();
    extra_mp3_title_t *title;
    while ((title = track->titles) && (int32_t)(track->taken - title->at) >= 0) {
        track->titles = title->next;
        memcpy(track->title, title->text, sizeof track->title);
        free(title);
        if (self->notify && !atomic_load(&self->closing) && !atomic_load(&track->cancelled)) {
            const char *text = track->title;
            dgx_tcl_method_post(self->tcl, self, "on_title", &text, NULL, 1);
        }
    }
    unlock();
}

static bytes_t next_bytes(dgx_tcl_mp3_player_t *self, extra_mp3_track_t *track, uint8_t *bytes, size_t *size)
{
    if (track->stream) {
        /* read before the bytes: what was received last is not missed */
        const bool all = atomic_load(&track->received);
        if (track->filling) {
            const size_t half = track->capacity / 2, enough = half < START_BYTES ? half : START_BYTES;
            if (!all && xStreamBufferBytesAvailable(track->stream) < enough) return NOTHING_YET;
            track->filling = false;
        }
        *size = xStreamBufferReceive(track->stream, bytes, CHUNK, 0);
        if (*size) {
            track->taken += *size;
            titles_due(self, track);
            return BYTES;
        }
        if (all) return THE_END;
        track->filling = true;
        return NOTHING_YET;
    }
    /* the program may free the pack once the player is destroyed: not read after that */
    lock();
    size_t count = atomic_load(&self->closing) ? 0 : track->size - track->taken;
    if (count > CHUNK) count = CHUNK;
    memcpy(bytes, track->data + track->taken, count);
    unlock();
    track->taken += count;
    *size = count;
    return count ? BYTES : THE_END;
}

/* ---- the task */

/* The output is the task's while a track plays. Of the two, destroy and the end of a track, the later gives it back: no
 * connection that is still to be closed keeps it. */
static bool output_take(dgx_tcl_mp3_player_t *self)
{
    lock();
    self->sounding = !atomic_load(&self->closing);
    const bool taken = self->sounding;
    unlock();
    return taken;
}

static void output_give(dgx_tcl_mp3_player_t *self)
{
    lock();
    self->sounding = false;
    const bool closing = atomic_load(&self->closing);
    unlock();
    if (closing) self->sink.release(self->sink.output);
}

static esp_err_t play_track(dgx_tcl_mp3_player_t *self, work_t *work, extra_mp3_track_t *track)
{
    const extra_audio_sink_t *sink = &self->sink;
    size_t left = 0, at = 0;
    bool begun = false, last = false;
    esp_err_t err = ESP_OK;
    work->rate = 0;
    work->ready = 0;
    while (err == ESP_OK && !atomic_load(&track->cancelled)) {
        if (!left && !last) {
            at = 0;
            const bytes_t got = next_bytes(self, track, work->bytes, &left);
            last = got == THE_END;
            if (got == NOTHING_YET) {
                if (!begun) {
                    vTaskDelay(pdMS_TO_TICKS(10));
                } else {
                    /* silence keeps the output going, and the mixer with it, until the network is back */
                    err = write_block(self, work);
                    memset(work->block, 0, sizeof work->block);
                    if (err == ESP_OK) err = sink->write(sink->output, work->block, FRAMES);
                }
                continue;
            }
        }
        size_t used, frames = FRAMES;
        const extra_mp3_result_t result = extra_mp3_decode(work->decoder, work->bytes + at, left, &used, work->decoded, &frames);
        at += used;
        left -= used;
        if (result == EXTRA_MP3_NO_MEMORY) {
            err = ESP_ERR_NO_MEM;
        } else if (result == EXTRA_MP3_FORMAT) {
            rate_set(work, extra_mp3_rate(work->decoder));
        } else if (frames) {
            if (!begun) {
                err = sink->begin(sink->output, track->stops);
                begun = err == ESP_OK;
                if (begun) {
                    atomic_store(&track->sounded, true);
                    atomic_store(&track->state, EXTRA_MP3_PLAYING);
                }
            }
            if (err == ESP_OK) err = resample(self, work, frames);
        } else if (!used && last) {
            break;
        } else if (!used && left) {
            /* a decoder that neither takes nor gives: past the byte */
            ++at;
            --left;
        }
        if (!work->rate && track->taken > LOOK_BYTES) err = ESP_ERR_NOT_SUPPORTED;
    }
    if (err == ESP_OK && begun && !atomic_load(&track->cancelled)) err = write_block(self, work);
    if (begun) sink->end(sink->output);
    if (atomic_load(&track->cancelled) || err == ESP_ERR_NOT_FINISHED) return ESP_OK;
    if (err == ESP_OK && track->stream) err = track->network_error;
    return err == ESP_OK && !begun ? ESP_ERR_NOT_SUPPORTED : err;
}

static void player_task(void *arg)
{
    dgx_tcl_mp3_player_t *self = arg;
    for (;;) {
        xSemaphoreTake(self->wake, portMAX_DELAY);
        lock();
        extra_mp3_track_t *track = self->next;
        self->next = NULL;
        unlock();
        if (track) {
            /* the memory of the decoder is held only while something plays */
            work_t *work = malloc(sizeof *work);
            if (work) work->decoder = extra_mp3_decoder_new(self->sink.channels);
            esp_err_t err = work && work->decoder ? ESP_OK : ESP_ERR_NO_MEM;
#ifdef CONFIG_DGX_TCL_EXTRA_MP3_HTTP
            const bool receives = err == ESP_OK && track->url;
            if (receives) err = extra_mp3_receive(track);
#endif
            if (err == ESP_OK && output_take(self)) {
                err = play_track(self, work, track);
                output_give(self);
            }
            atomic_store(&track->error, err);
            atomic_store(&track->state, EXTRA_MP3_ENDED);
            atomic_store(&track->cancelled, true);
            if (work) extra_mp3_decoder_free(work->decoder);
            free(work);
#ifdef CONFIG_DGX_TCL_EXTRA_MP3_HTTP
            /* one connection at a time: the next begins when this one is closed */
            if (receives) extra_mp3_receive_end(track);
#endif
            extra_mp3_track_release(track);
        }
        if (atomic_load(&self->closing)) break;
    }
    /* dgx_tcl_mp3_player_free() may still be giving wake */
    lock();
    unlock();
    vSemaphoreDelete(self->wake);
    free(self->ca);
    free(self);
    vTaskDelete(NULL);
}

/* ---- the class */

/* What plays ends, and the track, NULL for none, plays. Under the lock. */
static void replace(dgx_tcl_mp3_player_t *self, extra_mp3_track_t *track)
{
    if (self->track) atomic_store(&self->track->cancelled, true);
    if (self->next) {
        atomic_store(&self->next->state, EXTRA_MP3_ENDED);
        extra_mp3_track_release(self->next);
    }
    self->next = track_keep(track);
}

void dgx_tcl_mp3_player_free(dgx_tcl_mp3_player_t *self)
{
    lock();
    if (self->sounding) self->sink.leave(self->sink.output);
    else self->sink.release(self->sink.output);
    atomic_store(&self->closing, true);
    replace(self, NULL);
    extra_mp3_track_release(self->track);
    self->track = NULL;
    xSemaphoreGive(self->wake);
    unlock();
}

static esp_err_t hold_output(dgx_tcl_call_t *call, dgx_tcl_value_t output, int32_t rate, int32_t factor, bool linear,
    extra_audio_sink_t *sink)
{
#ifdef CONFIG_DGX_TCL_EXTRA_SYNTH
    void *mixer;
    if (dgx_tcl_value_ref(call, output, &dgx_tcl_synth_mixer_type, &mixer) == DGX_TCL_OK) return extra_mixer_hold(mixer, sink);
#endif
    return extra_audio_hold(call, output, rate, factor, linear, sink);
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_new(dgx_tcl_call_t *call, dgx_tcl_value_t output, int32_t rate, int32_t factor,
    bool linear, int32_t buffer, dgx_tcl_str_t ca, bool notify)
{
    if (buffer < 4096 || buffer > 4 * 1024 * 1024 || (ca.len && memchr(ca.text, '\0', ca.len)))
        return extra_error(call, ESP_ERR_INVALID_ARG);
    lock_create();
    dgx_tcl_mp3_player_t *self = calloc(1, sizeof *self);
    if (!self) return extra_error(call, ESP_ERR_NO_MEM);
    esp_err_t err = hold_output(call, output, rate, factor, linear, &self->sink);
    if (err != ESP_OK) {
        free(self);
        if (err != ESP_ERR_NOT_FOUND) return extra_error(call, err);
        return dgx_tcl_error_code(call, "-output is an i2s_tx, a pwm_audio or a mixer", "ESP_ERR", "ESP_ERR_INVALID_ARG",
            ESP_ERR_INVALID_ARG);
    }
    self->tcl = call->tcl;
    self->buffer = buffer;
    self->notify = notify;
    atomic_init(&self->closing, false);
    atomic_init(&self->volume, 255);
    self->ca = ca.len ? strndup(ca.text, ca.len) : NULL;
    self->wake = xSemaphoreCreateBinary();
    if (!self->wake || (ca.len && !self->ca) ||
        xTaskCreate(player_task, "tcl_mp3", TASK_STACK, self, TASK_PRIORITY, NULL) != pdPASS) {
        if (self->wake) vSemaphoreDelete(self->wake);
        self->sink.release(self->sink.output);
        free(self->ca);
        free(self);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    return dgx_tcl_return_instance(call, self);
}

/* A file of a pack, where it lies when the pack is mapped. A pack that is not mapped is read by one task at a time, so
 * the file is copied. */
static esp_err_t track_file(extra_mp3_track_t *track, const dgx_romfs_t *pack, const char *path)
{
    dgx_romfs_file_t file;
    esp_err_t err = dgx_romfs_find(pack, path, &file);
    if (err != ESP_OK) return err;
    if (file.is_dir) return ESP_ERR_INVALID_ARG;
    track->size = file.size;
    track->data = dgx_romfs_data(pack, &file);
    if (track->data) return ESP_OK;
    track->data = track->copy = heap_caps_malloc_prefer(file.size ? file.size : 1, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
    return track->copy ? dgx_romfs_read(pack, &file, 0, track->copy, file.size) : ESP_ERR_NO_MEM;
}

static esp_err_t track_url(const dgx_tcl_mp3_player_t *self, extra_mp3_track_t *track, dgx_tcl_str_t url, int32_t timeout)
{
    const bool tls = url.len > 8 && !strncmp(url.text, "https://", 8);
    if ((!tls && (url.len <= 7 || strncmp(url.text, "http://", 7))) || memchr(url.text, '\0', url.len) ||
        memchr(url.text, '\r', url.len) || memchr(url.text, '\n', url.len)) return ESP_ERR_INVALID_ARG;
#ifdef CONFIG_DGX_TCL_EXTRA_MP3_HTTP
    track->url = strndup(url.text, url.len);
    track->ca = self->ca;
    track->connect_ms = timeout > 0 && timeout < 10000 ? timeout : 10000;
    track->capacity = self->buffer;
    track->filling = true;
    track->storage = heap_caps_malloc_prefer(self->buffer + 1, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
    if (track->storage) track->stream = xStreamBufferCreateStatic(self->buffer + 1, 1, track->storage, &track->stream_state);
    return track->url && track->stream ? extra_mp3_network() : ESP_ERR_NO_MEM;
#else
    (void)self, (void)track, (void)timeout;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

typedef struct {
    extra_mp3_track_t *track;
    int64_t deadline;
} waiting_t;

static void waiting_end(dgx_tcl_call_t *call)
{
    waiting_t *waiting = (waiting_t *)call->state;
    if (!waiting) return;
    call->state = 0;
    extra_mp3_track_release(waiting->track);
    free(waiting);
}

static esp_err_t waiting_begin(dgx_tcl_call_t *call, extra_mp3_track_t *track, int32_t timeout)
{
    waiting_t *waiting = malloc(sizeof *waiting);
    if (!waiting) return ESP_ERR_NO_MEM;
    *waiting = (waiting_t){.track = track_keep(track),
        .deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000};
    call->state = (uintptr_t)waiting;
    return ESP_OK;
}

/* The error a track ended with, said to the script. */
static dgx_tcl_status_t track_error(dgx_tcl_call_t *call, const extra_mp3_track_t *track)
{
    const esp_err_t err = atomic_load(&track->error);
    if (err != ESP_ERR_INVALID_RESPONSE || !track->status) return extra_error(call, err);
    char message[48];
    snprintf(message, sizeof message, "the server answered with status %d", track->status);
    return dgx_tcl_error_code(call, message, "ESP_ERR", "ESP_ERR_INVALID_RESPONSE", err);
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_play(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self, dgx_tcl_value_t source,
    dgx_tcl_str_t path, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL || (call->entry && !self)) {
        waiting_end(call);
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("mp3_player play requires a script that can wait, or -timeout 0"));
        const extra_audio_sink_t *sink = &self->sink;
        if (sink->closed(sink->output)) return extra_error(call, ESP_ERR_INVALID_STATE);
        extra_mp3_track_t *track = calloc(1, sizeof *track);
        if (!track) return extra_error(call, ESP_ERR_NO_MEM);
        atomic_init(&track->refs, 1);
        track->stops = sink->stops(sink->output);
        esp_err_t err;
        if (path.len) {
            const dgx_romfs_t *pack;
            if (extra_pack_of(call, source, &pack) != DGX_TCL_OK) {
                extra_mp3_track_release(track);
                return DGX_TCL_ERROR;
            }
            err = track_file(track, pack, path.text);
        } else {
            dgx_tcl_str_t url;
            if (dgx_tcl_value_str(call, source, &url) != DGX_TCL_OK) {
                extra_mp3_track_release(track);
                return DGX_TCL_ERROR;
            }
            err = track_url(self, track, url, timeout);
        }
        if (err == ESP_OK && timeout) err = waiting_begin(call, track, timeout);
        if (err != ESP_OK) {
            extra_mp3_track_release(track);
            return extra_error(call, err);
        }
        lock();
        replace(self, track);
        extra_mp3_track_release(self->track);
        self->track = track;
        xSemaphoreGive(self->wake);
        unlock();
        if (!timeout) return DGX_TCL_OK;
    }
    const waiting_t *waiting = (const waiting_t *)call->state;
    extra_mp3_track_t *track = waiting->track;
    dgx_tcl_status_t status;
    const int state = atomic_load(&track->state);
    if (state == EXTRA_MP3_ENDED) {
        if (atomic_load(&track->error) != ESP_OK) status = track_error(call, track);
        /* ended by a stop or by another play before it sounded */
        else status = atomic_load(&track->sounded) ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    } else if (state == EXTRA_MP3_PLAYING) {
        status = DGX_TCL_OK;
    } else if (esp_timer_get_time() < waiting->deadline) {
        return dgx_tcl_wait_ms(call, 10);
    } else {
        atomic_store(&track->cancelled, true);
        status = extra_error(call, ESP_ERR_TIMEOUT);
    }
    waiting_end(call);
    return status;
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_stop(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self)
{
    lock();
    replace(self, NULL);
    unlock();
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_state(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self)
{
    const extra_mp3_track_t *track = self->track;
    const char *state = "idle";
    if (track && atomic_load(&track->state) != EXTRA_MP3_ENDED && !atomic_load(&track->cancelled))
        state = atomic_load(&track->state) == EXTRA_MP3_PLAYING && !atomic_load(&track->filling) ? "playing" : "waiting";
    return dgx_tcl_return_str(call, state, strlen(state));
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_title(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self)
{
    char title[EXTRA_MP3_TEXT] = "";
    lock();
    if (self->track) memcpy(title, self->track->title, sizeof title);
    unlock();
    return dgx_tcl_return_str(call, title, strlen(title));
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_station(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self)
{
    char station[EXTRA_MP3_TEXT] = "";
    lock();
    if (self->track) memcpy(station, self->track->station, sizeof station);
    unlock();
    return dgx_tcl_return_str(call, station, strlen(station));
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_volume(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self, int32_t value)
{
    if (value < 0 || value > 255) return extra_error(call, ESP_ERR_INVALID_ARG);
    atomic_store(&self->volume, value);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_mp3_mp3_player_wait(dgx_tcl_call_t *call, dgx_tcl_mp3_player_t *self, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL || (call->entry && !self)) {
        waiting_end(call);
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!self->track) return dgx_tcl_return_bool(call, true);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("mp3_player wait requires a script that can wait"));
        const esp_err_t err = waiting_begin(call, self->track, timeout);
        if (err != ESP_OK) return extra_error(call, err);
    }
    const waiting_t *waiting = (const waiting_t *)call->state;
    const extra_mp3_track_t *track = waiting->track;
    dgx_tcl_status_t status;
    if (atomic_load(&track->state) == EXTRA_MP3_ENDED)
        status = atomic_load(&track->error) == ESP_OK ? dgx_tcl_return_bool(call, true) : track_error(call, track);
    else if (esp_timer_get_time() < waiting->deadline) return dgx_tcl_wait_ms(call, 10);
    else status = dgx_tcl_return_bool(call, false);
    waiting_end(call);
    return status;
}

#ifdef CONFIG_DGX_TCL_EXTRA_MP3_HTTP
void extra_mp3_station(extra_mp3_track_t *track, const char *text, size_t size)
{
    lock();
    extra_mp3_utf8(track->station, text, size);
    unlock();
}

void extra_mp3_title(extra_mp3_track_t *track, const char *text, size_t size)
{
    extra_mp3_title_t *title = malloc(sizeof *title);
    if (!title) return;
    title->next = NULL;
    title->at = track->sent;
    extra_mp3_utf8(title->text, text, size);
    lock();
    extra_mp3_title_t **last = &track->titles;
    while (*last) last = &(*last)->next;
    *last = title;
    unlock();
}
#endif

dgx_tcl_status_t dgx_tcl_extra_mp3_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_mp3_commands, NULL);
}
