#include <pthread.h>
#include <stdatomic.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "ble_host.h"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const ble_host_owner_t *owner;
static SemaphoreHandle_t stopped;
static bool initialized;
static atomic_bool started;
/* Set when the host has synced with the controller; a sync that fails is
 * retried by NimBLE, and the flag stays clear until one succeeds. */
static atomic_bool synced;
/* nimble_port_deinit() failed part way: the host may be half freed, and a
 * second deinit could touch what the first released. */
static atomic_bool broken;

esp_err_t ble_host_claim(const ble_host_owner_t *claimant)
{
    pthread_mutex_lock(&lock);
    esp_err_t err = ESP_OK;
    if (owner || atomic_load(&broken)) err = ESP_ERR_INVALID_STATE;
    else if (!stopped && !(stopped = xSemaphoreCreateBinary())) err = ESP_ERR_NO_MEM;
    else owner = claimant;
    pthread_mutex_unlock(&lock);
    return err;
}

void ble_host_unclaim(const ble_host_owner_t *claimant)
{
    pthread_mutex_lock(&lock);
    if (owner == claimant) owner = NULL;
    pthread_mutex_unlock(&lock);
}

static void host_sync(void)
{
    if (owner && owner->sync) owner->sync(owner->context);
    atomic_store(&synced, true);
}

static void host_reset(int reason)
{
    /* The host syncs with the controller again; a stop must wait for it.
     * The flag goes first, before the owner's callback. A stop that has
     * just seen the host synced can still meet a reset that the controller
     * asks for at that moment: NimBLE runs the reset and the sync in its
     * own task, and only NimBLE could order them against a stop. */
    atomic_store(&synced, false);
    if (owner && owner->reset) owner->reset(owner->context, reason);
}

static void host_task(void *arg)
{
    nimble_port_run();
    xSemaphoreGive(stopped);
    /* Not nimble_port_freertos_deinit(): it deletes the task named by a handle
     * the next start may already have replaced with its own host task. */
    vTaskDelete(NULL);
}

esp_err_t ble_host_init(void)
{
    if (initialized || atomic_load(&broken)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) err = nimble_port_init();
    if (err == ESP_OK) initialized = true;
    return err;
}

esp_err_t ble_host_start(void)
{
    if (!initialized || atomic_load(&started)) return ESP_ERR_INVALID_STATE;
    atomic_store(&synced, false);
    ble_hs_cfg.sync_cb = host_sync;
    ble_hs_cfg.reset_cb = host_reset;
    /* The parameters of nimble_port_freertos_init(), which ignores whether the
     * task was created: without its task the host never starts, a stop finds
     * it off, and the host would stay initialized for good. */
    if (xTaskCreatePinnedToCore(host_task, "nimble_host", NIMBLE_HS_STACK_SIZE, NULL, configMAX_PRIORITIES - 4, NULL,
            NIMBLE_CORE) != pdPASS) return ESP_ERR_NO_MEM;
    atomic_store(&started, true);
    return ESP_OK;
}

esp_err_t ble_host_stop(void)
{
    if (atomic_load(&started)) {
        /* ble_hs_start() turns the host on, then talks to the controller in
         * ble_hs_sync(), which uses the host timer. A stop in that window
         * tears the timer down under it, and the host task crashes. Each
         * attempt waits for the start, or a resync after a reset, to finish
         * first; the sync callback ends it. A host that does not sync in
         * time is left running: the stop fails, and a later one tries again.
         * The host task turns the host on only when it runs its start
         * events; until then a stop request reports that the host is off,
         * and the stop is tried again, for a bounded time, so a start that
         * was cancelled at once still stops the host that is about to come
         * up. */
        int64_t deadline = esp_timer_get_time() + 3000000;
        int rc;
        for (;;) {
            while (!atomic_load(&synced) && esp_timer_get_time() < deadline)
                vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
            if (!atomic_load(&synced)) return ESP_FAIL;
            rc = nimble_port_stop();
            if (rc != BLE_HS_EALREADY || esp_timer_get_time() >= deadline) break;
            vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
        }
        if (rc) return ESP_FAIL;
        xSemaphoreTake(stopped, portMAX_DELAY);
        atomic_store(&started, false);
    }
    if (atomic_load(&broken)) return ESP_FAIL;
    if (initialized) {
        esp_err_t err = nimble_port_deinit();
        if (err != ESP_OK) {
            atomic_store(&broken, true);
            return err;
        }
        initialized = false;
    }
    return ESP_OK;
}

bool ble_host_initialized(void) { return initialized; }
bool ble_host_started(void) { return atomic_load(&started); }
bool ble_host_synced(void) { return atomic_load(&synced); }
bool ble_host_broken(void) { return atomic_load(&broken); }
