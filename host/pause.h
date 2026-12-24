#pragma once

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Waits as long as a transmission takes, rounded up to ticks: other tasks run meanwhile. */
static inline void pause_us(uint64_t us)
{
    const uint64_t tick = 1000000 / configTICK_RATE_HZ;
    vTaskDelay((us + tick - 1) / tick);
}
