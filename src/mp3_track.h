#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"

/* Bytes of a title or a name of a station with the 0 that ends it. */
#define EXTRA_MP3_TEXT 256

typedef enum { EXTRA_MP3_WAITING, EXTRA_MP3_PLAYING, EXTRA_MP3_ENDED } extra_mp3_state_t;

/* A title received and not yet heard. */
typedef struct extra_mp3_title {
    struct extra_mp3_title *next;
    size_t at;                 /* it begins after so many bytes of the stream */
    char text[EXTRA_MP3_TEXT];
} extra_mp3_title_t;

/* One file or one address asked for. The script, the player's task and the receiving task each hold a reference. */
typedef struct {
    atomic_uint refs;
    atomic_int state;
    atomic_int error;          /* set before state is EXTRA_MP3_ENDED */
    atomic_bool cancelled;     /* stopped, or replaced by another track */
    atomic_bool sounded;
    unsigned stops;            /* of the output when it was asked for */

    const uint8_t *data;       /* a file */
    size_t size;
    uint8_t *copy;
    size_t taken;              /* bytes the decoder has got */

    char *url;                 /* the network */
    const char *ca;            /* the player's, which outlives the receiving task */
    int connect_ms;
    StreamBufferHandle_t stream;
    StaticStreamBuffer_t stream_state;
    uint8_t *storage;
    size_t capacity;
    atomic_bool filling;       /* bytes are gathered before it sounds */
    atomic_bool received;      /* no more bytes come: network_error and status are set */
    esp_err_t network_error;
    int status;                /* of the HTTP answer that ended it, 0 for none */
    SemaphoreHandle_t receiver_done;
    StaticSemaphore_t receiver_done_buffer;
    size_t sent;               /* bytes put into the stream */
    /* under the lock of the players */
    char station[EXTRA_MP3_TEXT];
    char title[EXTRA_MP3_TEXT];
    extra_mp3_title_t *titles; /* the oldest first */
} extra_mp3_track_t;

void extra_mp3_track_release(extra_mp3_track_t *track);

void extra_mp3_station(extra_mp3_track_t *track, const char *text, size_t size);
/* A title that is heard after the bytes sent so far. */
void extra_mp3_title(extra_mp3_track_t *track, const char *text, size_t size);
/* As UTF-8, cut to fit: a text that is not UTF-8 is taken for Latin-1. */
void extra_mp3_utf8(char to[EXTRA_MP3_TEXT], const char *text, size_t size);

/* The network stack set up, in the task of the interpreter. */
esp_err_t extra_mp3_network(void);
/* Starts the task that receives the track; extra_mp3_receive_end() waits until it has ended, after cancelled is set. */
esp_err_t extra_mp3_receive(extra_mp3_track_t *track);
void extra_mp3_receive_end(extra_mp3_track_t *track);
