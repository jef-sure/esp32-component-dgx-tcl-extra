/*
 * The time slots of 1-Wire on a GPIO. Only the part of a slot whose length means something runs with the interrupts of
 * this core off, 60 microseconds at most; a pause between slots may be of any length.
 */
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "hal/gpio_ll.h"
#include "onewire.h"

/* flatten: a call into flash could wait for the cache in the middle of a slot */
#define SLOT IRAM_ATTR __attribute__((flatten, noinline))

static portMUX_TYPE slot_lock = portMUX_INITIALIZER_UNLOCKED;

static inline __attribute__((always_inline)) void drive(int pin, int level)
{
    gpio_ll_set_level(GPIO_LL_GET_HW(GPIO_PORT_0), pin, level);
}

static inline __attribute__((always_inline)) bool line(int pin)
{
    return gpio_ll_get_level(GPIO_LL_GET_HW(GPIO_PORT_0), pin);
}

esp_err_t extra_onewire_open(int pin, bool pullup)
{
    const gpio_config_t config = {
        .pin_bit_mask = UINT64_C(1) << pin, .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = pullup ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
    };
    esp_err_t err = gpio_set_level(pin, 1);
    return err == ESP_OK ? gpio_config(&config) : err;
}

void extra_onewire_close(int pin)
{
    gpio_reset_pin(pin);
}

SLOT static bool presence(int pin)
{
    portENTER_CRITICAL(&slot_lock);
    drive(pin, 1);
    esp_rom_delay_us(70);
    bool low = !line(pin);
    portEXIT_CRITICAL(&slot_lock);
    return low;
}

esp_err_t extra_onewire_reset(int pin, bool *present)
{
    drive(pin, 1);
    esp_rom_delay_us(10);
    if (!line(pin)) return ESP_ERR_INVALID_STATE;
    drive(pin, 0);
    esp_rom_delay_us(500);
    *present = presence(pin);
    esp_rom_delay_us(430);
    return line(pin) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

SLOT void extra_onewire_write_bit(int pin, bool bit)
{
    portENTER_CRITICAL(&slot_lock);
    drive(pin, 0);
    esp_rom_delay_us(bit ? 6 : 60);
    drive(pin, 1);
    portEXIT_CRITICAL(&slot_lock);
    esp_rom_delay_us(bit ? 64 : 10);
}

SLOT bool extra_onewire_read_bit(int pin)
{
    portENTER_CRITICAL(&slot_lock);
    drive(pin, 0);
    esp_rom_delay_us(3);
    drive(pin, 1);
    /* a device holds its 0 for 15 microseconds from the start of the slot */
    esp_rom_delay_us(9);
    bool bit = line(pin);
    portEXIT_CRITICAL(&slot_lock);
    esp_rom_delay_us(55);
    return bit;
}
