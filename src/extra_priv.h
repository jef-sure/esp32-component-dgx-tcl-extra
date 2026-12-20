#pragma once

#include "dgx_tcl_extra.h"
#include "esp_err.h"

static inline dgx_tcl_status_t extra_error(dgx_tcl_call_t *call, esp_err_t err)
{
    return dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
}

typedef struct extra_adc extra_adc_t;
typedef struct extra_pwm extra_pwm_t;
typedef struct extra_i2c_bus extra_i2c_bus_t;
typedef struct extra_i2c_device extra_i2c_device_t;
typedef struct extra_spi_bus extra_spi_bus_t;
typedef struct extra_spi_device extra_spi_device_t;
typedef struct extra_uart extra_uart_t;
typedef struct extra_led_strip extra_led_strip_t;

void extra_adc_free(extra_adc_t *adc);
void extra_pwm_free(extra_pwm_t *pwm);
void extra_i2c_bus_free(extra_i2c_bus_t *bus);
void extra_i2c_device_free(extra_i2c_device_t *device);
void extra_spi_bus_free(extra_spi_bus_t *bus);
void extra_spi_device_free(extra_spi_device_t *device);
void extra_uart_free(extra_uart_t *uart);
void extra_led_strip_free(extra_led_strip_t *strip);
