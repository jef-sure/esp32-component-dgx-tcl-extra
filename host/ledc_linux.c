#include "driver/ledc.h"
#include "hal/ledc_ll.h"
#include "unconnected.h"

/* What the driver of a chip chooses from: a slow frequency needs a slow clock. */
static const uint32_t clocks[] = {80000000, 1000000};

ledc_dev_t ledc_linux;
_Thread_local uint32_t ledc_linux_duty;

static uint32_t frequencies[LEDC_TIMER_MAX];

static bool valid(ledc_channel_t channel)
{
    return channel >= 0 && channel < SOC_LEDC_CHANNEL_NUM;
}

esp_err_t ledc_timer_config(const ledc_timer_config_t *config)
{
    if ((unsigned)config->timer_num >= LEDC_TIMER_MAX || !config->freq_hz || config->duty_resolution < 1 ||
        config->duty_resolution > SOC_LEDC_TIMER_BIT_WIDTH) return ESP_ERR_INVALID_ARG;
    const uint64_t steps = (uint64_t)config->freq_hz << config->duty_resolution;
    for (unsigned i = 0; i < sizeof clocks / sizeof *clocks; ++i) {
        const uint64_t clock = (uint64_t)clocks[i] << 8;
        const uint64_t divider = (clock + steps / 2) / steps;
        /* 10 bits of the whole part, not 0, and 8 of the fraction */
        if (divider < 256 || divider > 0x3ffff) continue;
        const uint64_t cycle = divider << config->duty_resolution;
        frequencies[config->timer_num] = (clock + cycle / 2) / cycle;
        return ESP_OK;
    }
    ESP_LOGE("ledc", "the frequency %u and the resolution %d cannot be had together", (unsigned)config->freq_hz,
        config->duty_resolution);
    return ESP_FAIL;
}

esp_err_t ledc_timer_pause(ledc_mode_t mode, ledc_timer_t timer)
{
    return (unsigned)timer < LEDC_TIMER_MAX ? ESP_OK : ESP_ERR_INVALID_ARG;
}

uint32_t ledc_get_freq(ledc_mode_t mode, ledc_timer_t timer)
{
    return (unsigned)timer < LEDC_TIMER_MAX ? frequencies[timer] : 0;
}

esp_err_t ledc_channel_config(const ledc_channel_config_t *config)
{
    if (!valid(config->channel) || !GPIO_IS_VALID_OUTPUT_GPIO(config->gpio_num)) return ESP_ERR_INVALID_ARG;
    UNCONNECTED("the PWM output on GPIO %d is connected to nothing", config->gpio_num);
    return ledc_set_duty(config->speed_mode, config->channel, config->duty);
}

esp_err_t ledc_set_duty(ledc_mode_t mode, ledc_channel_t channel, uint32_t duty)
{
    if (!valid(channel)) return ESP_ERR_INVALID_ARG;
    ledc_linux.duty[channel] = duty;
    return ESP_OK;
}

esp_err_t ledc_update_duty(ledc_mode_t mode, ledc_channel_t channel)
{
    return valid(channel) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

esp_err_t ledc_stop(ledc_mode_t mode, ledc_channel_t channel, uint32_t idle_level)
{
    return ledc_set_duty(mode, channel, 0);
}
