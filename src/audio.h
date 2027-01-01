#pragma once

#include <stdatomic.h>

#include "pack.h"
#include "pcm.h"

/* An output held by another object, the mixer, which writes it a stream of samples made as it goes. While it is held,
 * the output's own write and play answer that it is busy. */
typedef struct {
    void *output;
    uint32_t rate;     /* of the samples written */
    uint8_t channels;  /* 1, or 2 interleaved, left first */
    uint32_t latency;  /* frames the output keeps: a frame has gone out once so many were written after it */
    /* how many times the script has stopped the output itself; destroying it is a stop too, and closes it */
    unsigned (*stops)(void *output);
    bool (*closed)(void *output);
    /* the stream starts, for so many stops as the caller knows of: one more ends it. After an error there is no end() */
    esp_err_t (*begin)(void *output, unsigned stops);
    /* frames written, waiting while the output has no room; ESP_ERR_NOT_FINISHED once the output was stopped */
    esp_err_t (*write)(void *output, const int16_t *samples, size_t frames);
    /* what was written sounds to its end, or is dropped when the output was stopped; then the output is quiet */
    void (*end)(void *output);
    /* the holder is destroyed, and release() follows from its task once the sound has ended: who wants the output
     * meanwhile waits for that */
    void (*leave)(void *output);
    /* the output given back, free for write and play again */
    void (*release)(void *output);
} extra_audio_sink_t;

/* Whether an output is free, after a wait when it is being given back. */
bool extra_audio_idle(const atomic_bool *busy, const atomic_bool *leaving);

/* Frames kept between the driver and the ear: the DMA buffers on a chip, and on the linux target the audio device of the
 * computer, for which host/sound.c keeps up to a tenth of a second ahead. */
#if CONFIG_IDF_TARGET_LINUX
#define EXTRA_AUDIO_DRIVER_FRAMES(rate, dma) ((rate) / 10 + 256)
#else
#define EXTRA_AUDIO_DRIVER_FRAMES(rate, dma) (dma)
#endif

#ifdef CONFIG_DGX_TCL_EXTRA_I2S_TX
/* The I2S output held for a stream of stereo frames at its own rate; ESP_ERR_INVALID_STATE when it plays or is held. */
esp_err_t extra_i2s_tx_hold(dgx_tcl_i2s_tx_t *output, extra_audio_sink_t *sink);
#endif
#ifdef CONFIG_DGX_TCL_EXTRA_PWM_AUDIO
/* The PWM output held for a stream of mono frames at rate, 8000 or more, each sent factor times, stepped or joined by straight lines. */
esp_err_t extra_pwm_audio_hold(dgx_tcl_pwm_audio_t *output, uint32_t rate, unsigned factor, bool linear,
    extra_audio_sink_t *sink);
#endif

#ifdef CONFIG_DGX_TCL_EXTRA_SYNTH
/* A stream that the mixer adds to its sounds, of frames as its output takes them, one at a time. */
esp_err_t extra_mixer_hold(dgx_tcl_mixer_t *mixer, extra_audio_sink_t *sink);
#endif
/* The output a value of the script names, an i2s_tx, or a pwm_audio at the rate, the factor and the joining given;
 * ESP_ERR_NOT_FOUND when it is neither. */
esp_err_t extra_audio_hold(dgx_tcl_call_t *call, dgx_tcl_value_t output, int32_t rate, int32_t factor, bool linear,
    extra_audio_sink_t *sink);

/* A WAV file of PCM, 8 or 16 bits, mono or stereo, in a pack: its samples where they lie when the pack is mapped, or
 * read into *copy, which the caller frees. ESP_ERR_NOT_SUPPORTED for a file that is no such WAV. */
esp_err_t extra_wav_open(const dgx_romfs_t *pack, const char *path, dgx_tcl_pcm_t *pcm, uint8_t **copy);
