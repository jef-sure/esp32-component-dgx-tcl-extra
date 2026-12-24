#include <pthread.h>
#include <stdlib.h>

#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "esp_timer.h"
#include "pause.h"
#include "unconnected.h"

enum {
    CHANNELS = 8, /* sending and receiving together, as the ESP32 has them */
    CLOCK_HZ = 80000000,
    CLOCK_DIVIDER = 256 * 256, /* the most: that of the group by that of the channel */
    LONGEST = 32767,           /* the pulse that ends a reception, in ticks */
    FILTER = 255,              /* the shortest pulse taken, in ticks of the clock */
};

struct rmt_linux_channel {
    bool used;
    bool enabled;
    bool receiving;
    uint32_t resolution;
    int64_t end; /* the time when what is being sent will have been sent, us */
};

struct rmt_linux_encoder {char none;};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct rmt_linux_channel channels[CHANNELS];
static struct rmt_linux_encoder copy;

static esp_err_t new_channel(uint32_t resolution, rmt_channel_handle_t *channel)
{
    if (resolution > 2u * CLOCK_HZ || resolution < CLOCK_HZ / CLOCK_DIVIDER) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_ERR_NOT_FOUND;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < CHANNELS; ++i) {
        if (channels[i].used) continue;
        channels[i] = (struct rmt_linux_channel){.used = true, .resolution = resolution};
        *channel = &channels[i];
        err = ESP_OK;
        break;
    }
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t *config, rmt_channel_handle_t *channel)
{
    esp_err_t err = new_channel(config->resolution_hz, channel);
    if (err == ESP_OK) UNCONNECTED("the RMT output on GPIO %d is connected to nothing", config->gpio_num);
    return err;
}

esp_err_t rmt_new_rx_channel(const rmt_rx_channel_config_t *config, rmt_channel_handle_t *channel)
{
    esp_err_t err = new_channel(config->resolution_hz, channel);
    if (err == ESP_OK) UNCONNECTED("the RMT input on GPIO %d is connected to nothing and receives no pulses", config->gpio_num);
    return err;
}

esp_err_t rmt_del_channel(rmt_channel_handle_t channel)
{
    if (channel->enabled) return ESP_ERR_INVALID_STATE;
    pthread_mutex_lock(&lock);
    channel->used = false;
    pthread_mutex_unlock(&lock);
    return ESP_OK;
}

esp_err_t rmt_enable(rmt_channel_handle_t channel)
{
    if (channel->enabled) return ESP_ERR_INVALID_STATE;
    channel->enabled = true;
    return ESP_OK;
}

esp_err_t rmt_disable(rmt_channel_handle_t channel)
{
    if (!channel->enabled) return ESP_ERR_INVALID_STATE;
    channel->enabled = channel->receiving = false;
    channel->end = 0;
    return ESP_OK;
}

esp_err_t rmt_new_copy_encoder(const rmt_copy_encoder_config_t *config, rmt_encoder_handle_t *encoder)
{
    *encoder = &copy;
    return ESP_OK;
}

esp_err_t rmt_del_encoder(rmt_encoder_handle_t encoder)
{
    return ESP_OK;
}

esp_err_t rmt_transmit(rmt_channel_handle_t channel, rmt_encoder_handle_t encoder, const void *symbols, size_t size,
    const rmt_transmit_config_t *config)
{
    if (!channel->enabled) return ESP_ERR_INVALID_STATE;
    const rmt_symbol_word_t *symbol = symbols;
    uint64_t ticks = 0;
    for (size_t i = 0; i < size / sizeof *symbol; ++i) ticks += symbol[i].duration0 + symbol[i].duration1;
    channel->end = esp_timer_get_time() + ticks * 1000000 / channel->resolution;
    return ESP_OK;
}

esp_err_t rmt_tx_wait_all_done(rmt_channel_handle_t channel, int timeout_ms)
{
    const int64_t now = esp_timer_get_time(), left = channel->end - now;
    if (left <= 0) return ESP_OK;
    const bool late = timeout_ms >= 0 && left > (int64_t)timeout_ms * 1000;
    pause_us(late ? (int64_t)timeout_ms * 1000 : left);
    return late ? ESP_ERR_TIMEOUT : ESP_OK;
}

esp_err_t rmt_rx_register_event_callbacks(rmt_channel_handle_t channel, const rmt_rx_event_callbacks_t *callbacks, void *context)
{
    return ESP_OK; /* there is never anything to call them for */
}

esp_err_t rmt_receive(rmt_channel_handle_t channel, void *buffer, size_t size, const rmt_receive_config_t *config)
{
    if ((uint64_t)CLOCK_HZ * config->signal_range_min_ns / 1000000000 > FILTER ||
        (uint64_t)channel->resolution * config->signal_range_max_ns / 1000000000 > LONGEST) return ESP_ERR_INVALID_ARG;
    if (!channel->enabled || channel->receiving) return ESP_ERR_INVALID_STATE;
    channel->receiving = true;
    return ESP_OK;
}
