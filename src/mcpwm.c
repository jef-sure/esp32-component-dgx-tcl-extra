#include <math.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/mcpwm_prelude.h"
#include "extra_mcpwm_tcl.h"

typedef struct {
    mcpwm_cmpr_handle_t comparator;
    mcpwm_gen_handle_t generator;
    uint32_t ticks;
} pwm_output_t;

struct dgx_tcl_mcpwm {
    mcpwm_timer_handle_t timer;
    mcpwm_oper_handle_t oper;
    pwm_output_t outputs[2];
    uint32_t peak, period, resolution;
    bool enabled, running, center;
};

static esp_err_t force_output(const pwm_output_t *output, uint32_t peak, bool running)
{
    if (!output->generator) return ESP_OK;
    int level = !running || !output->ticks ? 0 : output->ticks == peak ? 1 : -1;
    return mcpwm_generator_set_force_level(output->generator, level, true);
}

static esp_err_t stop_outputs(dgx_tcl_mcpwm_t *pwm)
{
    esp_err_t err = force_output(&pwm->outputs[0], pwm->peak, false);
    esp_err_t other = force_output(&pwm->outputs[1], pwm->peak, false);
    if (err == ESP_OK) err = other;
    if (pwm->running) {
        other = mcpwm_timer_start_stop(pwm->timer, MCPWM_TIMER_STOP_EMPTY);
        if (err == ESP_OK) err = other;
        if (other == ESP_OK) pwm->running = false;
    }
    return err;
}

void dgx_tcl_mcpwm_free(dgx_tcl_mcpwm_t *pwm)
{
    stop_outputs(pwm);
    if (pwm->enabled) mcpwm_timer_disable(pwm->timer);
    for (unsigned i = 0; i < 2; ++i) {
        if (pwm->outputs[i].generator) mcpwm_del_generator(pwm->outputs[i].generator);
        if (pwm->outputs[i].comparator) mcpwm_del_comparator(pwm->outputs[i].comparator);
    }
    if (pwm->oper) mcpwm_del_operator(pwm->oper);
    if (pwm->timer) mcpwm_del_timer(pwm->timer);
    free(pwm);
}

static bool valid_pin(int pin) {return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);}
static bool valid_duty(double value) {return isfinite(value) && value >= 0 && value <= 100;}

static esp_err_t set_duty(dgx_tcl_mcpwm_t *pwm, pwm_output_t *output, double percent)
{
    uint32_t ticks = (uint32_t)(percent * pwm->peak / 100.0 + 0.5);
    /* Keep compare events away from the zero/peak events. At either
     * endpoint the generator's forced level supplies the constant output. */
    uint32_t compare = ticks == 0 ? 1 : ticks == pwm->peak ? pwm->peak - 1 : ticks;
    esp_err_t err = mcpwm_comparator_set_compare_value(output->comparator, compare);
    if (err != ESP_OK) return err;
    output->ticks = ticks;
    return force_output(output, pwm->peak, pwm->running);
}

static esp_err_t create_output(dgx_tcl_mcpwm_t *pwm, pwm_output_t *output, int pin, double percent)
{
    const mcpwm_comparator_config_t comparator = {.flags.update_cmp_on_tez = true};
    const mcpwm_generator_config_t generator = {.gen_gpio_num = pin};
    esp_err_t err = mcpwm_new_comparator(pwm->oper, &comparator, &output->comparator);
    if (err == ESP_OK) err = mcpwm_new_generator(pwm->oper, &generator, &output->generator);
    if (err == ESP_OK) err = mcpwm_generator_set_force_level(output->generator, 0, true);
    if (err == ESP_OK) err = mcpwm_generator_set_action_on_timer_event(output->generator,
        MCPWM_GEN_TIMER_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_EVENT_EMPTY, MCPWM_GEN_ACTION_HIGH));
    if (err == ESP_OK) err = mcpwm_generator_set_action_on_compare_event(output->generator,
        MCPWM_GEN_COMPARE_EVENT_ACTION(MCPWM_TIMER_DIRECTION_UP, output->comparator, MCPWM_GEN_ACTION_LOW));
    if (err == ESP_OK && pwm->center) err = mcpwm_generator_set_action_on_compare_event(output->generator,
        MCPWM_GEN_COMPARE_EVENT_ACTION(MCPWM_TIMER_DIRECTION_DOWN, output->comparator, MCPWM_GEN_ACTION_HIGH));
    if (err == ESP_OK) err = set_duty(pwm, output, percent);
    return err;
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_new(dgx_tcl_call_t *call, int32_t pin, int32_t pin_b, int32_t group,
    int32_t frequency, int32_t resolution, bool center, float duty, float duty_b)
{
    if (!valid_pin(pin) || (pin_b != -1 && (!valid_pin(pin_b) || pin_b == pin)) || group < 0 ||
        resolution <= 0 || frequency <= 0 || !valid_duty(duty) || !valid_duty(duty_b)) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint32_t period = ((uint64_t)resolution + frequency / 2) / frequency;
    if (center) period &= ~1u;
    uint32_t peak = center ? period / 2 : period;
    if (peak < 2) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_mcpwm_t *pwm = calloc(1, sizeof *pwm);
    if (!pwm) return extra_error(call, ESP_ERR_NO_MEM);
    pwm->peak = peak;
    pwm->period = period;
    pwm->resolution = resolution;
    pwm->center = center;
    const mcpwm_timer_config_t timer = {.group_id = group, .clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT,
        .resolution_hz = resolution, .period_ticks = period,
        .count_mode = center ? MCPWM_TIMER_COUNT_MODE_UP_DOWN : MCPWM_TIMER_COUNT_MODE_UP};
    const mcpwm_operator_config_t oper = {.group_id = group};
    esp_err_t err = mcpwm_new_timer(&timer, &pwm->timer);
    if (err == ESP_OK) err = mcpwm_new_operator(&oper, &pwm->oper);
    if (err == ESP_OK) err = mcpwm_operator_connect_timer(pwm->oper, pwm->timer);
    if (err == ESP_OK) err = create_output(pwm, &pwm->outputs[0], pin, duty);
    if (err == ESP_OK && pin_b >= 0) err = create_output(pwm, &pwm->outputs[1], pin_b, duty_b);
    if (err == ESP_OK) {
        err = mcpwm_timer_enable(pwm->timer);
        pwm->enabled = err == ESP_OK;
    }
    if (err != ESP_OK) {
        dgx_tcl_mcpwm_free(pwm);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, pwm);
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_start(dgx_tcl_call_t *call, dgx_tcl_mcpwm_t *self)
{
    if (self->running) return DGX_TCL_OK;
    esp_err_t err = mcpwm_timer_start_stop(self->timer, MCPWM_TIMER_START_NO_STOP);
    if (err == ESP_OK) {
        self->running = true;
        err = force_output(&self->outputs[0], self->peak, true);
        if (err == ESP_OK) err = force_output(&self->outputs[1], self->peak, true);
        if (err != ESP_OK) stop_outputs(self);
    }
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_stop(dgx_tcl_call_t *call, dgx_tcl_mcpwm_t *self)
{
    esp_err_t err = stop_outputs(self);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_duty(dgx_tcl_call_t *call, dgx_tcl_mcpwm_t *self, float percent, dgx_tcl_mcpwm_output_t output)
{
    pwm_output_t *selected = &self->outputs[output == DGX_TCL_MCPWM_OUTPUT_B ? 1 : 0];
    if (!selected->generator || !valid_duty(percent)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = set_duty(self, selected, percent);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_frequency(dgx_tcl_call_t *call, dgx_tcl_mcpwm_t *self)
{
    return dgx_tcl_return_int(call, self->resolution / self->period);
}

dgx_tcl_status_t dgx_tcl_mcpwm_mcpwm_running(dgx_tcl_call_t *call, dgx_tcl_mcpwm_t *self)
{
    return dgx_tcl_return_bool(call, self->running);
}

dgx_tcl_status_t dgx_tcl_extra_mcpwm_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_mcpwm_commands, NULL);
}
