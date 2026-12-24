#pragma once

#include "esp_log.h"

/* The drivers of the peripherals the computer does not have are those of a board with nothing connected to its pins:
 * they check their arguments and give out their channels as the drivers of ESP-IDF do, an output goes nowhere and an
 * input stays quiet. Each tells once in the log what it stands for when an object takes it. */
#define UNCONNECTED(format, ...) ESP_LOGW("linux", format, ##__VA_ARGS__)
