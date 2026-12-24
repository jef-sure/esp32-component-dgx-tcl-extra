#include "sound.h"

#include <SDL.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "pause.h"

static const char *TAG = "sound";

enum { STUCK_US = 2000000 }; /* a device that takes nothing for so long is given up */

struct sound {
    uint32_t rate;
    unsigned channels;
    SDL_AudioDeviceID device; /* 0: silent, by the clock */
    size_t ahead;
    size_t waited;   /* frames the device had not taken when last asked */
    int64_t moved;   /* the time when it last took some */
    int64_t end;     /* silent: the time when the frames given will have been played */
    size_t tail;     /* the last frames, equal to one another */
    int16_t last[2];
};

/* The scheduler switches tasks from a signal. The threads SDL starts must never get it, they have the mask of the one
 * that starts them; and a task must not be switched off with a lock of SDL held, its thread would wait. */
static sigset_t signals_off(void)
{
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &old);
    return old;
}

static void signals_back(sigset_t old)
{
    /* the task may end after this, and what SDL keeps for its thread, the text of an error, would stay */
    SDL_TLSCleanup();
    pthread_sigmask(SIG_SETMASK, &old, NULL);
}

sound_t *host_sound_open(uint32_t rate, unsigned channels)
{
    sound_t *sound = calloc(1, sizeof *sound);
    if (!sound) return NULL;
    sound->rate = rate;
    sound->channels = channels;
    /* some 20 ms at a time, a power of two */
    SDL_AudioSpec spec = {.freq = rate, .format = AUDIO_S16SYS, .channels = channels, .samples = 256};
    while (spec.samples < rate / 64 && spec.samples < 4096) spec.samples *= 2;
    char error[128] = "";
    const sigset_t old = signals_off();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        sound->device = SDL_OpenAudioDevice(NULL, 0, &spec, NULL, 0);
        if (sound->device) SDL_PauseAudioDevice(sound->device, 0);
        else {
            snprintf(error, sizeof error, "%s", SDL_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    } else snprintf(error, sizeof error, "%s", SDL_GetError());
    signals_back(old);
    if (!sound->device) ESP_LOGW(TAG, "no audio device, the sound is silent: %s", error);
    sound->ahead = 3 * spec.samples;
    if (sound->ahead < rate / 16) sound->ahead = rate / 16;
    return sound;
}

static void close_device(sound_t *sound)
{
    if (!sound->device) return;
    const sigset_t old = signals_off();
    SDL_CloseAudioDevice(sound->device);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    signals_back(old);
    sound->device = 0;
}

void host_sound_close(sound_t *sound)
{
    if (!sound) return;
    close_device(sound);
    free(sound);
}

size_t host_sound_ahead(const sound_t *sound)
{
    return sound->ahead;
}

size_t host_sound_waiting(sound_t *sound)
{
    const int64_t now = esp_timer_get_time();
    if (sound->device) {
        const sigset_t old = signals_off();
        const size_t waiting = SDL_GetQueuedAudioSize(sound->device) / (sound->channels * sizeof(int16_t));
        signals_back(old);
        if (!waiting || waiting < sound->waited) sound->moved = now;
        sound->waited = waiting;
        if (now - sound->moved < STUCK_US) return waiting;
        ESP_LOGW(TAG, "the audio device takes nothing, the sound is silent");
        close_device(sound);
    }
    return sound->end > now ? (uint64_t)(sound->end - now) * sound->rate / 1000000 : 0;
}

static void remember(sound_t *sound, const int16_t *frames, size_t count)
{
    const size_t size = sound->channels * sizeof *frames;
    for (size_t i = 0; i < count; ++i, frames += sound->channels) {
        if (memcmp(frames, sound->last, size)) {
            memcpy(sound->last, frames, size);
            sound->tail = 0;
        } else ++sound->tail;
    }
}

void host_sound_put(sound_t *sound, const int16_t *frames, size_t count)
{
    remember(sound, frames, count);
    const int64_t now = esp_timer_get_time();
    if (sound->device) {
        if (!sound->waited) sound->moved = now;
        const sigset_t old = signals_off();
        const int failed = SDL_QueueAudio(sound->device, frames, count * sound->channels * sizeof *frames);
        signals_back(old);
        if (failed) ESP_LOGW(TAG, "%u frames are lost: no memory", (unsigned)count);
        else sound->waited += count;
    }
    if (sound->end < now) sound->end = now;
    sound->end += (uint64_t)count * 1000000 / sound->rate;
}

void host_sound_finish(sound_t *sound)
{
    while (host_sound_waiting(sound) > sound->tail) pause_us(1000);
    if (sound->device) {
        const sigset_t old = signals_off();
        SDL_ClearQueuedAudio(sound->device);
        signals_back(old);
    }
    sound->waited = 0;
    sound->end = 0;
    sound->tail = 0;
    sound->last[0] = sound->last[1] = 0;
}
