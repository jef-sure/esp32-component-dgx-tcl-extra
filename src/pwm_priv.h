#pragma once

#include "driver/ledc.h"
#include "extra_priv.h"

esp_err_t extra_pwm_open(dgx_tcl_pwm_t **result, int32_t pin, int32_t channel, int32_t timer,
    int32_t frequency, int32_t resolution, float duty);
ledc_channel_t extra_pwm_channel(const dgx_tcl_pwm_t *pwm);
