#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "audio.h"
#ifdef CONFIG_DGX_TCL_EXTRA_I2S_TX
#include "extra_i2s_tx_tcl.h"
#endif
#ifdef CONFIG_DGX_TCL_EXTRA_PWM_AUDIO
#include "extra_pwm_audio_tcl.h"
#endif

/* the longest wait for an output being given back: far more than its buffers hold */
enum { LEAVE_MS = 1000 };

static uint32_t u32_at(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t u16_at(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* RIFF WAVE: its chunks after the 12 bytes of the head, "fmt " of PCM before "data"; a chunk of an odd size is followed
 * by a byte of padding. The length of the whole in the head is not looked at: programs that write to a pipe leave it
 * wrong, and every chunk is held against the size of the file. */
static esp_err_t parse_wav(const uint8_t *bytes, size_t size, dgx_tcl_pcm_t *pcm)
{
    if (size < 12 || memcmp(bytes, "RIFF", 4) || memcmp(bytes + 8, "WAVE", 4)) return ESP_ERR_NOT_SUPPORTED;
    bool format = false;
    for (size_t at = 12; size - at >= 8;) {
        const uint32_t length = u32_at(bytes + at + 4);
        const uint8_t *chunk = bytes + at + 8;
        if (length > size - at - 8) return ESP_ERR_NOT_SUPPORTED;
        if (!memcmp(bytes + at, "fmt ", 4)) {
            if (length < 16 || u16_at(chunk) != 1) return ESP_ERR_NOT_SUPPORTED;
            const unsigned channels = u16_at(chunk + 2), bits = u16_at(chunk + 14);
            if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) || u16_at(chunk + 12) != channels * bits / 8)
                return ESP_ERR_NOT_SUPPORTED;
            pcm->channels = channels;
            pcm->rate = u32_at(chunk + 4);
            pcm->bits = bits;
            format = true;
        } else if (!memcmp(bytes + at, "data", 4)) {
            if (!format) return ESP_ERR_NOT_SUPPORTED;
            pcm->data = chunk;
            pcm->size = length;
            /* a last frame cut short is left out */
            pcm->size -= pcm->size % (pcm->channels * (pcm->bits / 8));
            return extra_pcm_valid(pcm) ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
        }
        at += 8 + (size_t)length + (length & 1);
        if (at > size) break;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t extra_wav_open(const dgx_romfs_t *pack, const char *path, dgx_tcl_pcm_t *pcm, uint8_t **copy)
{
    *copy = NULL;
    memset(pcm, 0, sizeof *pcm);
    dgx_romfs_file_t file;
    esp_err_t err = dgx_romfs_find(pack, path, &file);
    if (err != ESP_OK) return err;
    if (file.is_dir) return ESP_ERR_INVALID_ARG;
    const uint8_t *bytes = dgx_romfs_data(pack, &file);
    if (!bytes) {
        /* a pack that is not mapped, a file of an SD card: the whole file into memory */
        *copy = malloc(file.size ? file.size : 1);
        if (!*copy) return ESP_ERR_NO_MEM;
        err = dgx_romfs_read(pack, &file, 0, *copy, file.size);
        bytes = *copy;
    }
    if (err == ESP_OK) err = parse_wav(bytes, file.size, pcm);
    if (err != ESP_OK) {
        free(*copy);
        *copy = NULL;
    }
    return err;
}

bool extra_audio_idle(const atomic_bool *busy, const atomic_bool *leaving)
{
    const TickType_t start = xTaskGetTickCount();
    while (atomic_load(busy)) {
        if (!atomic_load(leaving) || xTaskGetTickCount() - start > pdMS_TO_TICKS(LEAVE_MS)) return false;
        vTaskDelay(1);
    }
    return true;
}

esp_err_t extra_audio_hold(dgx_tcl_call_t *call, dgx_tcl_value_t output, int32_t rate, int32_t factor, bool linear,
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
