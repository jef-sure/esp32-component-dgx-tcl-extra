#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "pause.h"
#include "sound.h"
#include "unconnected.h"

enum { FRAME = 2 * sizeof(int16_t) }; /* of what is sent */

struct i2s_linux_channel {
    i2s_chan_handle_t *place;
    bool sends;
    bool slave;
    bool enabled;
    uint32_t rate;
    size_t frame;      /* bytes */
    size_t block;      /* frames of a DMA buffer: so many come at a time */
    size_t room;       /* frames all the DMA buffers hold */
    size_t loaded;     /* frames given before the channel was enabled */
    int64_t started;
    uint64_t received; /* frames read since then, or lost because nobody read them in time */
    sound_t *sound;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
/* Each port sends and receives. */
static i2s_chan_handle_t ports[SOC_I2S_NUM][2];

esp_err_t i2s_new_channel(const i2s_chan_config_t *config, i2s_chan_handle_t *tx, i2s_chan_handle_t *rx)
{
    if (!tx == !rx) return ESP_ERR_NOT_SUPPORTED;
    if (config->id < I2S_NUM_AUTO || config->id >= SOC_I2S_NUM) return ESP_ERR_INVALID_ARG;
    struct i2s_linux_channel *channel = calloc(1, sizeof *channel);
    if (!channel) return ESP_ERR_NO_MEM;
    channel->sends = tx;
    channel->slave = config->role == I2S_ROLE_SLAVE;
    channel->block = config->dma_frame_num;
    channel->room = (size_t)config->dma_frame_num * config->dma_desc_num;
    const int first = config->id < 0 ? 0 : config->id, last = config->id < 0 ? SOC_I2S_NUM - 1 : config->id;
    pthread_mutex_lock(&lock);
    for (int i = first; i <= last && !channel->place; ++i)
        if (!ports[i][channel->sends]) *(channel->place = &ports[i][channel->sends]) = channel;
    pthread_mutex_unlock(&lock);
    if (!channel->place) {
        free(channel);
        return ESP_ERR_NOT_FOUND;
    }
    *(tx ? tx : rx) = channel;
    return ESP_OK;
}

esp_err_t i2s_del_channel(i2s_chan_handle_t channel)
{
    if (channel->enabled) return ESP_ERR_INVALID_STATE;
    pthread_mutex_lock(&lock);
    *channel->place = NULL;
    pthread_mutex_unlock(&lock);
    host_sound_close(channel->sound);
    free(channel);
    return ESP_OK;
}

esp_err_t i2s_channel_init_std_mode(i2s_chan_handle_t channel, const i2s_std_config_t *config)
{
    channel->rate = config->clk_cfg.sample_rate_hz;
    channel->frame = config->slot_cfg.data_bit_width / 8 * config->slot_cfg.slot_mode;
    if (channel->sends && channel->frame != FRAME) return ESP_ERR_NOT_SUPPORTED;
    if (channel->sends) ESP_LOGI("linux", "the I2S output on GPIO %d sounds on the computer", config->gpio_cfg.dout);
    else UNCONNECTED("the I2S input on GPIO %d is connected to nothing%s", config->gpio_cfg.din,
        channel->slave ? " and has no clock" : ": it receives silence");
    return ESP_OK;
}

static esp_err_t need_sound(i2s_chan_handle_t channel)
{
    if (!channel->sound) channel->sound = host_sound_open(channel->rate, 2);
    return channel->sound ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t i2s_channel_enable(i2s_chan_handle_t channel)
{
    if (channel->enabled) return ESP_ERR_INVALID_STATE;
    if (channel->sends && need_sound(channel) != ESP_OK) return ESP_ERR_NO_MEM;
    channel->enabled = true;
    channel->loaded = 0;
    channel->received = 0;
    channel->started = esp_timer_get_time();
    return ESP_OK;
}

esp_err_t i2s_channel_disable(i2s_chan_handle_t channel)
{
    if (!channel->enabled) return ESP_ERR_INVALID_STATE;
    if (channel->sends) host_sound_finish(channel->sound);
    channel->enabled = false;
    return ESP_OK;
}

esp_err_t i2s_channel_preload_data(i2s_chan_handle_t channel, const void *data, size_t size, size_t *loaded)
{
    if (channel->enabled) return ESP_ERR_INVALID_STATE;
    if (need_sound(channel) != ESP_OK) return ESP_ERR_NO_MEM;
    size_t frames = size / FRAME;
    if (frames > channel->room - channel->loaded) frames = channel->room - channel->loaded;
    host_sound_put(channel->sound, data, frames);
    channel->loaded += frames;
    *loaded = frames * FRAME;
    return ESP_OK;
}

esp_err_t i2s_channel_write(i2s_chan_handle_t channel, const void *data, size_t size, size_t *written, uint32_t timeout_ms)
{
    *written = 0;
    if (!channel->enabled) return ESP_ERR_INVALID_STATE;
    /* The device goes on whatever happens, as the clock of a chip does, but takes much at a time: no timeout here. */
    size_t ahead = host_sound_ahead(channel->sound);
    if (ahead < channel->room) ahead = channel->room;
    while (host_sound_waiting(channel->sound) >= ahead) pause_us(1000);
    host_sound_put(channel->sound, data, size / FRAME);
    *written = size;
    return ESP_OK;
}

esp_err_t i2s_channel_read(i2s_chan_handle_t channel, void *data, size_t size, size_t *received, uint32_t timeout_ms)
{
    *received = 0;
    if (!channel->enabled) return ESP_ERR_INVALID_STATE;
    if (channel->slave) {
        pause_us((uint64_t)timeout_ms * 1000);
        return ESP_ERR_TIMEOUT;
    }
    const size_t frames = size / channel->frame;
    const int64_t deadline = esp_timer_get_time() + (int64_t)timeout_ms * 1000;
    for (;;) {
        const int64_t now = esp_timer_get_time();
        uint64_t come = (uint64_t)(now - channel->started) * channel->rate / 1000000;
        come -= come % channel->block;
        if (come > channel->received + channel->room) channel->received = come - channel->room;
        size_t count = come - channel->received;
        if (count > frames - *received / channel->frame) count = frames - *received / channel->frame;
        memset((uint8_t *)data + *received, 0, count * channel->frame);
        channel->received += count;
        *received += count * channel->frame;
        if (*received / channel->frame == frames) break;
        if (now >= deadline) return ESP_ERR_TIMEOUT;
        pause_us(1000);
    }
    /* a frame asked for in part */
    memset((uint8_t *)data + *received, 0, size - *received);
    *received = size;
    return ESP_OK;
}
