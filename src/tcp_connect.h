#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Resolves the host and connects a non-blocking TCP socket to the first
 * address that accepts before the deadline (esp_timer microseconds).
 * cancelled is polled while waiting. Returns the descriptor, or -1 with
 * ESP_ERR_NOT_FOUND, ESP_ERR_TIMEOUT, ESP_ERR_INVALID_STATE (cancelled)
 * or ESP_FAIL in err. Runs in a worker task: resolution may block. */
int extra_tcp_connect(int family, const char *host, uint16_t port, int64_t deadline,
    bool (*cancelled)(void *arg), void *arg, esp_err_t *err);
