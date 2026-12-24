#pragma once
/*
 * driver/mcpwm_prelude.h of ESP-IDF for its linux target, as far as this component uses it: motor PWM on pins that go
 * nowhere. The timers, operators, comparators and generators are given out as the ESP32 has them.
 */
#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MCPWM_TIMER_CLK_SRC_DEFAULT } mcpwm_timer_clock_source_t;
typedef enum { MCPWM_TIMER_COUNT_MODE_UP, MCPWM_TIMER_COUNT_MODE_UP_DOWN } mcpwm_timer_count_mode_t;
typedef enum { MCPWM_TIMER_START_NO_STOP, MCPWM_TIMER_STOP_EMPTY } mcpwm_timer_start_stop_cmd_t;
typedef enum { MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_DIRECTION_DOWN } mcpwm_timer_direction_t;
typedef enum { MCPWM_TIMER_EVENT_EMPTY } mcpwm_timer_event_t;
typedef enum { MCPWM_GEN_ACTION_LOW, MCPWM_GEN_ACTION_HIGH } mcpwm_generator_action_t;
typedef struct mcpwm_linux_timer *mcpwm_timer_handle_t;
typedef struct mcpwm_linux_operator *mcpwm_oper_handle_t;
typedef struct mcpwm_linux_comparator *mcpwm_cmpr_handle_t;
typedef struct mcpwm_linux_generator *mcpwm_gen_handle_t;

typedef struct {
    int group_id;
    mcpwm_timer_clock_source_t clk_src;
    uint32_t resolution_hz;
    mcpwm_timer_count_mode_t count_mode;
    uint32_t period_ticks;
} mcpwm_timer_config_t;

typedef struct {
    int group_id;
} mcpwm_operator_config_t;

typedef struct {
    struct {
        uint32_t update_cmp_on_tez : 1;
    } flags;
} mcpwm_comparator_config_t;

typedef struct {
    int gen_gpio_num;
} mcpwm_generator_config_t;

typedef struct {
    mcpwm_timer_direction_t direction;
    mcpwm_timer_event_t event;
    mcpwm_generator_action_t action;
} mcpwm_gen_timer_event_action_t;

typedef struct {
    mcpwm_timer_direction_t direction;
    mcpwm_cmpr_handle_t comparator;
    mcpwm_generator_action_t action;
} mcpwm_gen_compare_event_action_t;

#define MCPWM_GEN_TIMER_EVENT_ACTION(direction_, event_, action_) \
    ((mcpwm_gen_timer_event_action_t){.direction = (direction_), .event = (event_), .action = (action_)})
#define MCPWM_GEN_COMPARE_EVENT_ACTION(direction_, comparator_, action_) \
    ((mcpwm_gen_compare_event_action_t){.direction = (direction_), .comparator = (comparator_), .action = (action_)})

esp_err_t mcpwm_new_timer(const mcpwm_timer_config_t *config, mcpwm_timer_handle_t *timer);
esp_err_t mcpwm_del_timer(mcpwm_timer_handle_t timer);
esp_err_t mcpwm_timer_enable(mcpwm_timer_handle_t timer);
esp_err_t mcpwm_timer_disable(mcpwm_timer_handle_t timer);
esp_err_t mcpwm_timer_start_stop(mcpwm_timer_handle_t timer, mcpwm_timer_start_stop_cmd_t command);
esp_err_t mcpwm_new_operator(const mcpwm_operator_config_t *config, mcpwm_oper_handle_t *oper);
esp_err_t mcpwm_del_operator(mcpwm_oper_handle_t oper);
esp_err_t mcpwm_operator_connect_timer(mcpwm_oper_handle_t oper, mcpwm_timer_handle_t timer);
esp_err_t mcpwm_new_comparator(mcpwm_oper_handle_t oper, const mcpwm_comparator_config_t *config, mcpwm_cmpr_handle_t *comparator);
esp_err_t mcpwm_del_comparator(mcpwm_cmpr_handle_t comparator);
esp_err_t mcpwm_comparator_set_compare_value(mcpwm_cmpr_handle_t comparator, uint32_t ticks);
esp_err_t mcpwm_new_generator(mcpwm_oper_handle_t oper, const mcpwm_generator_config_t *config, mcpwm_gen_handle_t *generator);
esp_err_t mcpwm_del_generator(mcpwm_gen_handle_t generator);
esp_err_t mcpwm_generator_set_force_level(mcpwm_gen_handle_t generator, int level, bool hold);
esp_err_t mcpwm_generator_set_action_on_timer_event(mcpwm_gen_handle_t generator, mcpwm_gen_timer_event_action_t action);
esp_err_t mcpwm_generator_set_action_on_compare_event(mcpwm_gen_handle_t generator, mcpwm_gen_compare_event_action_t action);

#ifdef __cplusplus
}
#endif
