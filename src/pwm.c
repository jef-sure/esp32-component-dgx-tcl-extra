#include <pthread.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "soc/soc_caps.h"
#include "extra_pwm_tcl.h"
#include "pwm_priv.h"

/* Use the low-speed group, available on all LEDC targets. Timer settings
 * are shared only by channels using the same frequency and resolution. */
static pthread_mutex_t pwm_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    unsigned users;
    int32_t frequency;
    int32_t resolution;
} timers[SOC_LEDC_TIMER_NUM];
static struct {
    bool used;
    int32_t pin;
} channels[SOC_LEDC_CHANNEL_NUM];

struct extra_pwm {
    int32_t pin;
    ledc_channel_t channel;
    ledc_timer_t timer;
    int32_t resolution;
};

static int choose_channel(int32_t channel)
{
    if (channel >= 0) return channels[channel].used ? -1 : channel;
    for (int i = 0; i < SOC_LEDC_CHANNEL_NUM; ++i)
        if (!channels[i].used) return i;
    return -1;
}

static bool matches(int timer, int32_t frequency, int32_t resolution)
{
    return timers[timer].users && timers[timer].frequency == frequency && timers[timer].resolution == resolution;
}

static int choose_timer(int32_t timer, int32_t frequency, int32_t resolution)
{
    if (timer >= 0) return !timers[timer].users || matches(timer, frequency, resolution) ? timer : -1;
    for (int i = 0; i < SOC_LEDC_TIMER_NUM; ++i)
        if (matches(i, frequency, resolution)) return i;
    for (int i = 0; i < SOC_LEDC_TIMER_NUM; ++i)
        if (!timers[i].users) return i;
    return -1;
}

static uint32_t duty_count(int32_t bits, float percent)
{
    return (uint32_t)((float)((UINT32_C(1) << bits) - 1) * (percent / 100.0f) + 0.5f);
}

static esp_err_t configure_pwm(dgx_tcl_pwm_t *pwm, int32_t channel, int32_t timer, int32_t frequency, float duty)
{
    for (int i = 0; i < SOC_LEDC_CHANNEL_NUM; ++i)
        if (channels[i].used && channels[i].pin == pwm->pin) return ESP_ERR_INVALID_STATE;
    channel = choose_channel(channel);
    timer = choose_timer(timer, frequency, pwm->resolution);
    if (channel < 0 || timer < 0) return ESP_ERR_INVALID_STATE;

    if (!timers[timer].users) {
        const ledc_timer_config_t config = {
            .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = timer, .duty_resolution = pwm->resolution,
            .freq_hz = frequency, .clk_cfg = LEDC_AUTO_CLK,
        };
        esp_err_t err = ledc_timer_config(&config);
        if (err != ESP_OK) return err;
    }
    const ledc_channel_config_t config = {
        .gpio_num = pwm->pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = channel,
        .timer_sel = timer, .duty = duty_count(pwm->resolution, duty), .hpoint = 0,
    };
    esp_err_t err = ledc_channel_config(&config);
    if (err == ESP_OK && duty == 100.0f) {
        err = ledc_stop(LEDC_LOW_SPEED_MODE, channel, 1);
        if (err != ESP_OK) {
            ledc_stop(LEDC_LOW_SPEED_MODE, channel, 0);
            gpio_reset_pin(pwm->pin);
        }
    }
    if (err != ESP_OK) {
        if (!timers[timer].users) ledc_timer_pause(LEDC_LOW_SPEED_MODE, timer);
        return err;
    }
    pwm->channel = channel;
    pwm->timer = timer;
    timers[timer].users++;
    timers[timer].frequency = frequency;
    timers[timer].resolution = pwm->resolution;
    channels[channel].used = true;
    channels[channel].pin = pwm->pin;
    return ESP_OK;
}

void dgx_tcl_pwm_free(dgx_tcl_pwm_t *pwm)
{
    pthread_mutex_lock(&pwm_lock);
    ledc_stop(LEDC_LOW_SPEED_MODE, pwm->channel, 0);
    gpio_reset_pin(pwm->pin);
    channels[pwm->channel].used = false;
    if (--timers[pwm->timer].users == 0) ledc_timer_pause(LEDC_LOW_SPEED_MODE, pwm->timer);
    pthread_mutex_unlock(&pwm_lock);
    free(pwm);
}

esp_err_t extra_pwm_open(dgx_tcl_pwm_t **result, int32_t pin, int32_t channel, int32_t timer, int32_t frequency, int32_t resolution, float duty)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(pin) || channel < -1 || channel >= SOC_LEDC_CHANNEL_NUM ||
        timer < -1 || timer >= SOC_LEDC_TIMER_NUM || frequency <= 0 || resolution < 1 || resolution > SOC_LEDC_TIMER_BIT_WIDTH ||
        !(duty >= 0.0f && duty <= 100.0f)) return ESP_ERR_INVALID_ARG;
    dgx_tcl_pwm_t *pwm = calloc(1, sizeof *pwm);
    if (!pwm) return ESP_ERR_NO_MEM;
    pwm->pin = pin;
    pwm->resolution = resolution;
    pthread_mutex_lock(&pwm_lock);
    esp_err_t err = configure_pwm(pwm, channel, timer, frequency, duty);
    pthread_mutex_unlock(&pwm_lock);
    if (err != ESP_OK) {
        free(pwm);
        return err;
    }
    *result = pwm;
    return ESP_OK;
}

ledc_channel_t extra_pwm_channel(const dgx_tcl_pwm_t *pwm)
{
    return pwm->channel;
}

dgx_tcl_status_t dgx_tcl_pwm_pwm_new(dgx_tcl_call_t *call, int32_t pin, int32_t channel, int32_t timer, int32_t frequency, int32_t resolution, float duty)
{
    dgx_tcl_pwm_t *pwm;
    esp_err_t err = extra_pwm_open(&pwm, pin, channel, timer, frequency, resolution, duty);
    return err == ESP_OK ? dgx_tcl_return_instance(call, pwm) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_pwm_pwm_duty(dgx_tcl_call_t *call, dgx_tcl_pwm_t *self, float percent)
{
    if (!(percent >= 0.0f && percent <= 100.0f)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&pwm_lock);
    esp_err_t err;
    if (percent == 100.0f) {
        err = ledc_stop(LEDC_LOW_SPEED_MODE, self->channel, 1);
    } else {
        err = ledc_set_duty(LEDC_LOW_SPEED_MODE, self->channel, duty_count(self->resolution, percent));
        if (err == ESP_OK) err = ledc_update_duty(LEDC_LOW_SPEED_MODE, self->channel);
    }
    pthread_mutex_unlock(&pwm_lock);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_pwm_pwm_frequency(dgx_tcl_call_t *call, dgx_tcl_pwm_t *self)
{
    return dgx_tcl_return_int(call, ledc_get_freq(LEDC_LOW_SPEED_MODE, self->timer));
}

dgx_tcl_status_t dgx_tcl_pwm_pwm_stop(dgx_tcl_call_t *call, dgx_tcl_pwm_t *self, bool level)
{
    pthread_mutex_lock(&pwm_lock);
    esp_err_t err = ledc_stop(LEDC_LOW_SPEED_MODE, self->channel, level);
    pthread_mutex_unlock(&pwm_lock);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_pwm_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_pwm_commands, NULL);
}
