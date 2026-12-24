#pragma once
/*
 * led_strip.h of the component espressif/led_strip for the linux target of ESP-IDF, as far as this component uses it: a
 * strip on a pin that goes nowhere, which keeps the colours it was given.
 */
#include <stdbool.h>
#include <stdint.h>

#include "driver/rmt_common.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LED_MODEL_WS2812, LED_MODEL_SK6812, LED_MODEL_WS2811 } led_model_t;

/* Without the order of the components: nobody is there to see it. */
typedef union {
    struct {
        uint32_t num_components;
    } format;
} led_color_component_format_t;

#define LED_STRIP_LINUX_FORMAT(components) ((led_color_component_format_t){.format = {.num_components = (components)}})
#define LED_STRIP_COLOR_COMPONENT_FMT_GRB LED_STRIP_LINUX_FORMAT(3)
#define LED_STRIP_COLOR_COMPONENT_FMT_RGB LED_STRIP_LINUX_FORMAT(3)
#define LED_STRIP_COLOR_COMPONENT_FMT_GRBW LED_STRIP_LINUX_FORMAT(4)
#define LED_STRIP_COLOR_COMPONENT_FMT_RGBW LED_STRIP_LINUX_FORMAT(4)

typedef struct led_strip_linux *led_strip_handle_t;

typedef struct {
    int strip_gpio_num;
    uint32_t max_leds;
    led_model_t led_model;
    led_color_component_format_t color_component_format;
} led_strip_config_t;

typedef struct {
    rmt_clock_source_t clk_src;
    struct {
        uint32_t with_dma : 1;
    } flags;
} led_strip_rmt_config_t;

esp_err_t led_strip_new_rmt_device(const led_strip_config_t *config, const led_strip_rmt_config_t *rmt, led_strip_handle_t *strip);
esp_err_t led_strip_del(led_strip_handle_t strip);
esp_err_t led_strip_set_pixel(led_strip_handle_t strip, uint32_t index, uint32_t red, uint32_t green, uint32_t blue);
esp_err_t led_strip_set_pixel_rgbw(led_strip_handle_t strip, uint32_t index, uint32_t red, uint32_t green, uint32_t blue, uint32_t white);
/* Lasts as long as the bits of the strip on its wire, 1.25 us each. */
esp_err_t led_strip_refresh(led_strip_handle_t strip);
esp_err_t led_strip_clear(led_strip_handle_t strip);

#ifdef __cplusplus
}
#endif
