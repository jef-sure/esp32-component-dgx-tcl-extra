#include <pthread.h>
#include <stddef.h>

#include "driver/mcpwm_prelude.h"
#include "unconnected.h"

enum {
    GROUPS = 2, TIMERS = 3, OPERATORS = 3, OUTPUTS = 2, /* comparators, and generators, in an operator */
    CLOCK_HZ = 160000000,
    CLOCK_DIVIDER = 256 * 256, /* the most: that of the group by that of the timer */
    COUNTS = 65536,
};

struct mcpwm_linux_timer {
    bool used;
    bool enabled;
    uint32_t peak;
};

struct mcpwm_linux_comparator {
    bool used;
    mcpwm_oper_handle_t oper;
};

struct mcpwm_linux_generator {bool used;};

struct mcpwm_linux_operator {
    bool used;
    mcpwm_timer_handle_t timer;
    struct mcpwm_linux_comparator comparators[OUTPUTS];
    struct mcpwm_linux_generator generators[OUTPUTS];
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct mcpwm_linux_timer timers[GROUPS][TIMERS];
static struct mcpwm_linux_operator operators[GROUPS][OPERATORS];

esp_err_t mcpwm_new_timer(const mcpwm_timer_config_t *config, mcpwm_timer_handle_t *timer)
{
    const uint32_t peak = config->count_mode == MCPWM_TIMER_COUNT_MODE_UP_DOWN ? config->period_ticks / 2 : config->period_ticks;
    if (config->group_id < 0 || config->group_id >= GROUPS || !peak || peak >= COUNTS) return ESP_ERR_INVALID_ARG;
    if (config->resolution_hz > CLOCK_HZ || config->resolution_hz < CLOCK_HZ / CLOCK_DIVIDER) return ESP_ERR_INVALID_STATE;
    esp_err_t err = ESP_ERR_NOT_FOUND;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < TIMERS && err != ESP_OK; ++i) {
        struct mcpwm_linux_timer *made = &timers[config->group_id][i];
        if (made->used) continue;
        *made = (struct mcpwm_linux_timer){.used = true, .peak = peak};
        *timer = made;
        err = ESP_OK;
    }
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t mcpwm_del_timer(mcpwm_timer_handle_t timer)
{
    if (timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->used = false;
    return ESP_OK;
}

esp_err_t mcpwm_timer_enable(mcpwm_timer_handle_t timer)
{
    if (timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->enabled = true;
    return ESP_OK;
}

esp_err_t mcpwm_timer_disable(mcpwm_timer_handle_t timer)
{
    if (!timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->enabled = false;
    return ESP_OK;
}

esp_err_t mcpwm_timer_start_stop(mcpwm_timer_handle_t timer, mcpwm_timer_start_stop_cmd_t command)
{
    return timer->enabled ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t mcpwm_new_operator(const mcpwm_operator_config_t *config, mcpwm_oper_handle_t *oper)
{
    if (config->group_id < 0 || config->group_id >= GROUPS) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_ERR_NOT_FOUND;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < OPERATORS && err != ESP_OK; ++i) {
        struct mcpwm_linux_operator *made = &operators[config->group_id][i];
        if (made->used) continue;
        *made = (struct mcpwm_linux_operator){.used = true};
        *oper = made;
        err = ESP_OK;
    }
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t mcpwm_del_operator(mcpwm_oper_handle_t oper)
{
    for (unsigned i = 0; i < OUTPUTS; ++i)
        if (oper->comparators[i].used || oper->generators[i].used) return ESP_ERR_INVALID_STATE;
    oper->used = false;
    return ESP_OK;
}

esp_err_t mcpwm_operator_connect_timer(mcpwm_oper_handle_t oper, mcpwm_timer_handle_t timer)
{
    oper->timer = timer;
    return ESP_OK;
}

esp_err_t mcpwm_new_comparator(mcpwm_oper_handle_t oper, const mcpwm_comparator_config_t *config, mcpwm_cmpr_handle_t *comparator)
{
    for (unsigned i = 0; i < OUTPUTS; ++i) {
        if (oper->comparators[i].used) continue;
        oper->comparators[i] = (struct mcpwm_linux_comparator){.used = true, .oper = oper};
        *comparator = &oper->comparators[i];
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t mcpwm_del_comparator(mcpwm_cmpr_handle_t comparator)
{
    comparator->used = false;
    return ESP_OK;
}

esp_err_t mcpwm_comparator_set_compare_value(mcpwm_cmpr_handle_t comparator, uint32_t ticks)
{
    if (!comparator->oper->timer) return ESP_ERR_INVALID_STATE;
    return ticks <= comparator->oper->timer->peak ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t mcpwm_new_generator(mcpwm_oper_handle_t oper, const mcpwm_generator_config_t *config, mcpwm_gen_handle_t *generator)
{
    for (unsigned i = 0; i < OUTPUTS; ++i) {
        if (oper->generators[i].used) continue;
        oper->generators[i].used = true;
        *generator = &oper->generators[i];
        UNCONNECTED("the MCPWM output on GPIO %d is connected to nothing", config->gen_gpio_num);
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t mcpwm_del_generator(mcpwm_gen_handle_t generator)
{
    generator->used = false;
    return ESP_OK;
}

esp_err_t mcpwm_generator_set_force_level(mcpwm_gen_handle_t generator, int level, bool hold)
{
    return ESP_OK;
}

esp_err_t mcpwm_generator_set_action_on_timer_event(mcpwm_gen_handle_t generator, mcpwm_gen_timer_event_action_t action)
{
    return ESP_OK;
}

esp_err_t mcpwm_generator_set_action_on_compare_event(mcpwm_gen_handle_t generator, mcpwm_gen_compare_event_action_t action)
{
    return ESP_OK;
}
