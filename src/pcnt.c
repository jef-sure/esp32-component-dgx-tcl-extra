#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "extra_pcnt_tcl.h"

typedef struct channel_node {
    struct channel_node *next;
    pcnt_channel_handle_t handle;
} channel_node_t;

struct dgx_tcl_pcnt {
    pcnt_unit_handle_t unit;
    channel_node_t *channels;
    int count;
    bool enabled;
    bool running;
};

void dgx_tcl_pcnt_free(dgx_tcl_pcnt_t *counter)
{
    if (counter->running) pcnt_unit_stop(counter->unit);
    if (counter->enabled) pcnt_unit_disable(counter->unit);
    while (counter->channels) {
        channel_node_t *node = counter->channels;
        counter->channels = node->next;
        pcnt_del_channel(node->handle);
        free(node);
    }
    if (counter->unit) pcnt_del_unit(counter->unit);
    free(counter);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_new(dgx_tcl_call_t *call, int32_t low, int32_t high, bool accumulate, int32_t filter)
{
    if (low >= 0 || low < INT16_MIN || high <= 0 || high > INT16_MAX || filter < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_pcnt_t *counter = calloc(1, sizeof *counter);
    if (!counter) return extra_error(call, ESP_ERR_NO_MEM);
    const pcnt_unit_config_t config = {.low_limit = low, .high_limit = high, .flags.accum_count = accumulate};
    esp_err_t err = pcnt_new_unit(&config, &counter->unit);
    if (err == ESP_OK && accumulate) err = pcnt_unit_add_watch_point(counter->unit, low);
    if (err == ESP_OK && accumulate) err = pcnt_unit_add_watch_point(counter->unit, high);
    /* ESP-IDF applies new watch points when the count is cleared. */
    if (err == ESP_OK && accumulate) err = pcnt_unit_clear_count(counter->unit);
    if (err == ESP_OK && filter) {
        const pcnt_glitch_filter_config_t noise = {.max_glitch_ns = filter};
        err = pcnt_unit_set_glitch_filter(counter->unit, &noise);
    }
    if (err != ESP_OK) {
        dgx_tcl_pcnt_free(counter);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, counter);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_channel(dgx_tcl_call_t *call, dgx_tcl_pcnt_t *self, int32_t edge,
    int32_t level, dgx_tcl_pcnt_positive_t positive, dgx_tcl_pcnt_negative_t negative,
    dgx_tcl_pcnt_level_high_t level_high, dgx_tcl_pcnt_level_low_t level_low)
{
    if (edge < 0 || edge >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(edge) ||
        (level != -1 && (level < 0 || level >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(level)))) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (self->enabled) return extra_error(call, ESP_ERR_INVALID_STATE);
    channel_node_t *node = calloc(1, sizeof *node);
    if (!node) return extra_error(call, ESP_ERR_NO_MEM);
    const pcnt_chan_config_t config = {.edge_gpio_num = edge, .level_gpio_num = level, .flags.virt_level_io_level = 1};
    esp_err_t err = pcnt_new_channel(self->unit, &config, &node->handle);
    if (err == ESP_OK) err = pcnt_channel_set_edge_action(node->handle, (pcnt_channel_edge_action_t)positive, (pcnt_channel_edge_action_t)negative);
    if (err == ESP_OK) err = pcnt_channel_set_level_action(node->handle, (pcnt_channel_level_action_t)level_high, (pcnt_channel_level_action_t)level_low);
    if (err != ESP_OK) {
        if (node->handle) pcnt_del_channel(node->handle);
        free(node);
        return extra_error(call, err);
    }
    node->next = self->channels;
    self->channels = node;
    return dgx_tcl_return_int(call, self->count++);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_start(dgx_tcl_call_t *call, dgx_tcl_pcnt_t *self)
{
    if (self->running || !self->channels) return extra_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = ESP_OK;
    if (!self->enabled) {
        err = pcnt_unit_enable(self->unit);
        if (err != ESP_OK) return extra_error(call, err);
        self->enabled = true;
    }
    err = pcnt_unit_start(self->unit);
    self->running = err == ESP_OK;
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_stop(dgx_tcl_call_t *call, dgx_tcl_pcnt_t *self)
{
    if (!self->enabled) return extra_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = self->running ? pcnt_unit_stop(self->unit) : ESP_OK;
    if (err == ESP_OK) {
        self->running = false;
        err = pcnt_unit_disable(self->unit);
        if (err == ESP_OK) self->enabled = false;
    }
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_count(dgx_tcl_call_t *call, dgx_tcl_pcnt_t *self)
{
    int value;
    esp_err_t err = pcnt_unit_get_count(self->unit, &value);
    return err == ESP_OK ? dgx_tcl_return_int(call, value) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_pcnt_pcnt_clear(dgx_tcl_call_t *call, dgx_tcl_pcnt_t *self)
{
    esp_err_t err = pcnt_unit_clear_count(self->unit);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_pcnt_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_pcnt_commands, NULL);
}
