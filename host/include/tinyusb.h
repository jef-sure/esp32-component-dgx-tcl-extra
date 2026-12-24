#pragma once
/*
 * tinyusb.h of the component espressif/esp_tinyusb for the linux target of ESP-IDF, as far as this component uses it: a
 * device whose cable is not plugged in. A report is never taken, so what sends one waits until its timeout.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CONFIG_TINYUSB_HID_COUNT
#define CONFIG_TINYUSB_HID_COUNT 1
#endif

typedef struct {
    struct {
        const uint8_t *full_speed_config;
    } descriptor;
} tinyusb_config_t;

esp_err_t tinyusb_driver_install(const tinyusb_config_t *config);
esp_err_t tinyusb_driver_uninstall(void);
bool tud_inited(void);

#ifdef __cplusplus
}
#endif
