#pragma once
/* esp_netif_sntp.h for the linux target: the computer keeps its own time, so the clock is synchronized at once and no
 * server is asked. */
#include <stddef.h>
#include "esp_err.h"
#include "esp_sntp.h"

typedef struct {
    bool wait_for_sync;
    void (*sync_cb)(struct timeval *time);
    const char *server;
} esp_sntp_config_t;

#define ESP_NETIF_SNTP_DEFAULT_CONFIG(name) {.server = (name)}

static inline esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    struct timeval now;
    gettimeofday(&now, NULL);
    if (config->sync_cb) config->sync_cb(&now);
    return ESP_OK;
}

static inline void esp_netif_sntp_deinit(void) {}
