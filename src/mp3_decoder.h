#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The decoder of esphome/micro-mp3, which is C++, for C. */
typedef struct extra_mp3_decoder extra_mp3_decoder_t;

typedef enum {
    EXTRA_MP3_OK,        /* samples, or nothing when it has used up the bytes */
    EXTRA_MP3_FORMAT,    /* the rate is known, or is another one from here on; no samples */
    EXTRA_MP3_DAMAGED,   /* a frame left out */
    EXTRA_MP3_NO_MEMORY,
} extra_mp3_result_t;

/* Gives so many channels, 1 or 2, whatever the stream has. NULL without memory. */
extra_mp3_decoder_t *extra_mp3_decoder_new(unsigned channels);
void extra_mp3_decoder_free(extra_mp3_decoder_t *decoder);
/* Takes up to size bytes and gives up to *frames frames; *used and *frames say how many of each. With no bytes it gives
 * what is left. */
extra_mp3_result_t extra_mp3_decode(extra_mp3_decoder_t *decoder, const uint8_t *bytes, size_t size, size_t *used,
    int16_t *samples, size_t *frames);
uint32_t extra_mp3_rate(const extra_mp3_decoder_t *decoder);

#ifdef __cplusplus
}
#endif
