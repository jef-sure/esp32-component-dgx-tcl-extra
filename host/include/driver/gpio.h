#pragma once
/*
 * driver/gpio.h of DGX for the linux target, with what the drivers of this folder need of it. A pin has the number a
 * script gives it, as on a chip, and nothing is connected to it.
 */
#include_next "driver/gpio.h"

#ifndef GPIO_NUM_MAX
#define GPIO_NUM_MAX 64
#endif

#ifdef __cplusplus
extern "C" {
#endif

static inline esp_err_t gpio_reset_pin(gpio_num_t pin)
{
    return GPIO_IS_VALID_GPIO(pin) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

#ifdef __cplusplus
}
#endif
