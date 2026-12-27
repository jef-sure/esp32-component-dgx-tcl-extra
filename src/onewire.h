#pragma once

#include <stdbool.h>

#include "esp_err.h"

/* The 1-Wire line of one pin, open drain: its owner calls these from one task at a time. */
esp_err_t extra_onewire_open(int pin, bool pullup);
void extra_onewire_close(int pin);
/* Whether a device has answered; ESP_ERR_INVALID_STATE when the line stays low, shorted or without a pull-up resistor. */
esp_err_t extra_onewire_reset(int pin, bool *present);
void extra_onewire_write_bit(int pin, bool bit);
bool extra_onewire_read_bit(int pin);
