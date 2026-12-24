#pragma once

#include <stddef.h>
#include <stdint.h>

/* A stream of 16-bit samples that sounds on the computer, through the default audio device of SDL. Without one, on a
 * server for example, it is silent and lasts as long. One task at a time uses a stream. */
typedef struct sound sound_t;

/* NULL without memory. */
sound_t *host_sound_open(uint32_t rate, unsigned channels);
void host_sound_close(sound_t *sound);
/* How many frames to keep ahead: fewer, and the sound breaks when the computer is busy. */
size_t host_sound_ahead(const sound_t *sound);
/* Frames given and not yet taken by the device. */
size_t host_sound_waiting(sound_t *sound);
void host_sound_put(sound_t *sound, const int16_t *frames, size_t count);
/* Waits until all the sound is out, not for a tail of equal frames, which is silence, and drops that tail. */
void host_sound_finish(sound_t *sound);
