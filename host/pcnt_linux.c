#include <pthread.h>

#include "driver/pulse_cnt.h"
#include "unconnected.h"

enum { UNITS = 8, CHANNELS = 2, APB_MHZ = 80, FILTER = 1023 };

struct pcnt_linux_channel {bool used;};

struct pcnt_linux_unit {
    bool used;
    bool enabled;
    struct pcnt_linux_channel channels[CHANNELS];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct pcnt_linux_unit units[UNITS];

esp_err_t pcnt_new_unit(const pcnt_unit_config_t *config, pcnt_unit_handle_t *unit)
{
    esp_err_t err = ESP_ERR_NOT_FOUND;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < UNITS; ++i) {
        if (units[i].used) continue;
        units[i] = (struct pcnt_linux_unit){.used = true};
        *unit = &units[i];
        err = ESP_OK;
        break;
    }
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t pcnt_del_unit(pcnt_unit_handle_t unit)
{
    if (unit->enabled) return ESP_ERR_INVALID_STATE;
    for (unsigned i = 0; i < CHANNELS; ++i)
        if (unit->channels[i].used) return ESP_ERR_INVALID_STATE;
    pthread_mutex_lock(&lock);
    unit->used = false;
    pthread_mutex_unlock(&lock);
    return ESP_OK;
}

esp_err_t pcnt_unit_add_watch_point(pcnt_unit_handle_t unit, int count)
{
    return ESP_OK;
}

esp_err_t pcnt_unit_set_glitch_filter(pcnt_unit_handle_t unit, const pcnt_glitch_filter_config_t *config)
{
    if (unit->enabled) return ESP_ERR_INVALID_STATE;
    return (uint64_t)APB_MHZ * config->max_glitch_ns / 1000 <= FILTER ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t pcnt_unit_enable(pcnt_unit_handle_t unit)
{
    if (unit->enabled) return ESP_ERR_INVALID_STATE;
    unit->enabled = true;
    return ESP_OK;
}

esp_err_t pcnt_unit_disable(pcnt_unit_handle_t unit)
{
    if (!unit->enabled) return ESP_ERR_INVALID_STATE;
    unit->enabled = false;
    return ESP_OK;
}

esp_err_t pcnt_unit_start(pcnt_unit_handle_t unit)
{
    return unit->enabled ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t pcnt_unit_stop(pcnt_unit_handle_t unit)
{
    return unit->enabled ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t pcnt_unit_clear_count(pcnt_unit_handle_t unit)
{
    return ESP_OK;
}

esp_err_t pcnt_unit_get_count(pcnt_unit_handle_t unit, int *count)
{
    *count = 0;
    return ESP_OK;
}

esp_err_t pcnt_new_channel(pcnt_unit_handle_t unit, const pcnt_chan_config_t *config, pcnt_channel_handle_t *channel)
{
    if (unit->enabled) return ESP_ERR_INVALID_STATE;
    for (unsigned i = 0; i < CHANNELS; ++i) {
        if (unit->channels[i].used) continue;
        unit->channels[i].used = true;
        *channel = &unit->channels[i];
        UNCONNECTED("the pulse counter on GPIO %d is connected to nothing and counts nothing", config->edge_gpio_num);
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t pcnt_del_channel(pcnt_channel_handle_t channel)
{
    channel->used = false;
    return ESP_OK;
}

esp_err_t pcnt_channel_set_edge_action(pcnt_channel_handle_t channel, pcnt_channel_edge_action_t positive,
    pcnt_channel_edge_action_t negative)
{
    return ESP_OK;
}

esp_err_t pcnt_channel_set_level_action(pcnt_channel_handle_t channel, pcnt_channel_level_action_t high,
    pcnt_channel_level_action_t low)
{
    return ESP_OK;
}
