#include <stdlib.h>
#include <string.h>

#include "led_strip.h"
#include "pause.h"
#include "unconnected.h"

struct led_strip_linux {
    uint32_t count;
    unsigned components;
    uint8_t colors[];
};

esp_err_t led_strip_new_rmt_device(const led_strip_config_t *config, const led_strip_rmt_config_t *rmt, led_strip_handle_t *strip)
{
    const unsigned components = config->color_component_format.format.num_components;
    struct led_strip_linux *made = calloc(1, sizeof *made + (size_t)config->max_leds * components);
    if (!made) return ESP_ERR_NO_MEM;
    made->count = config->max_leds;
    made->components = components;
    *strip = made;
    UNCONNECTED("no LED strip is connected to GPIO %d", config->strip_gpio_num);
    return ESP_OK;
}

esp_err_t led_strip_del(led_strip_handle_t strip)
{
    free(strip);
    return ESP_OK;
}

esp_err_t led_strip_set_pixel(led_strip_handle_t strip, uint32_t index, uint32_t red, uint32_t green, uint32_t blue)
{
    if (index >= strip->count) return ESP_ERR_INVALID_ARG;
    uint8_t *color = strip->colors + (size_t)index * strip->components;
    color[0] = red;
    color[1] = green;
    color[2] = blue;
    if (strip->components == 4) color[3] = 0;
    return ESP_OK;
}

esp_err_t led_strip_set_pixel_rgbw(led_strip_handle_t strip, uint32_t index, uint32_t red, uint32_t green, uint32_t blue, uint32_t white)
{
    if (strip->components != 4) return ESP_ERR_INVALID_ARG;
    esp_err_t err = led_strip_set_pixel(strip, index, red, green, blue);
    if (err == ESP_OK) strip->colors[(size_t)index * 4 + 3] = white;
    return err;
}

esp_err_t led_strip_refresh(led_strip_handle_t strip)
{
    pause_us((uint64_t)strip->count * strip->components * 10); /* 8 bits of 1.25 us each */
    return ESP_OK;
}

esp_err_t led_strip_clear(led_strip_handle_t strip)
{
    memset(strip->colors, 0, (size_t)strip->count * strip->components);
    return led_strip_refresh(strip);
}
