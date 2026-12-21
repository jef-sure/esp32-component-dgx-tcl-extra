#pragma once

#include <stdbool.h>
#include "esp_err.h"

/* The NimBLE host is one per chip, and one object owns it at a time: a BLE
 * server or a BLE client. The owner claims it when it is made, starts and
 * stops it from a task that may wait, and lets it go when it is freed. */
typedef struct {
    /* Called in the host task when the host has synced with the controller;
     * the host counts as synced only after it returns. */
    void (*sync)(void *context);
    /* Called in the host task when the host resets; it syncs again after. */
    void (*reset)(void *context, int reason);
    void *context;
} ble_host_owner_t;

/* ESP_ERR_INVALID_STATE when another object owns the host, or when a stop
 * could not deinitialize it: then nothing owns it again before a restart. */
esp_err_t ble_host_claim(const ble_host_owner_t *owner);
void ble_host_unclaim(const ble_host_owner_t *owner);

/* nvs_flash_init() and nimble_port_init(); between this and ble_host_start()
 * the owner registers its GATT services. */
esp_err_t ble_host_init(void);
/* Starts the host task; the owner's sync callback runs when it is ready. */
esp_err_t ble_host_start(void);
/* Stops the host task, waiting for a start in progress, and deinitializes
 * the host. On ESP_FAIL the host could not be stopped; with the host broken
 * afterwards, deinit failed part way and must not be repeated. */
esp_err_t ble_host_stop(void);

bool ble_host_initialized(void);
bool ble_host_started(void);
bool ble_host_synced(void);
bool ble_host_broken(void);
