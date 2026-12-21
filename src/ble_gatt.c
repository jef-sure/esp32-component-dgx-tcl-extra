#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "os/os_mbuf.h"
#include "io.h"
#include "extra_ble_gatt_tcl.h"

struct dgx_tcl_ble_characteristic {
    dgx_tcl_ble_characteristic_t *next;
    dgx_tcl_ble_service_t *service;
    ble_uuid_any_t uuid;
    uint16_t flags;
    uint16_t handle;
    size_t size;
    size_t capacity;
    bool active;
    bool events;
    uint8_t value[];
};

struct dgx_tcl_ble_service {
    dgx_tcl_ble_service_t *next;
    dgx_tcl_ble_server_t *server;
    ble_uuid_any_t uuid;
    dgx_tcl_ble_characteristic_t *characteristics;
    bool active;
};

struct dgx_tcl_ble_server {
    extra_io_work_t cleanup;
    extra_io_worker_t *worker;
    dgx_tcl_t *tcl;
    pthread_mutex_t lock;
    /* Start, stop and destruction run in the network worker, whose tasks
     * may take them at the same time; this keeps them one at a time. */
    pthread_mutex_t operation;
    SemaphoreHandle_t stopped;
    dgx_tcl_ble_service_t *services;
    struct ble_gatt_svc_def *definitions;
    char name[27];
    atomic_uint refs;
    atomic_bool closing;
    atomic_bool busy;
    atomic_bool started;
    atomic_bool running;
    atomic_bool advertising;
    atomic_bool connected;
    /* Set when the host has finished its start, successfully or not. */
    atomic_bool synced;
    atomic_int startup_error;
    bool initialized;
    /* nimble_port_deinit() failed part way: the host may be half freed, and
     * a second deinit could touch what the first released. */
    atomic_bool broken;
    uint8_t address_type;
};

static pthread_mutex_t global_lock = PTHREAD_MUTEX_INITIALIZER;
static dgx_tcl_ble_server_t *current_server;

static esp_err_t parse_uuid(dgx_tcl_str_t text, ble_uuid_any_t *uuid)
{
    if (!text.len || memchr(text.text, '\0', text.len)) return ESP_ERR_INVALID_ARG;
    return ble_uuid_from_str(uuid, text.text) == 0 ? ESP_OK : ESP_ERR_INVALID_ARG;
}

static bool service_active(const dgx_tcl_ble_service_t *service)
{
    return service->active && !atomic_load(&service->server->closing);
}

static bool characteristic_active(const dgx_tcl_ble_characteristic_t *characteristic)
{
    return characteristic->active && service_active(characteristic->service);
}

static int access_characteristic(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *context, void *arg)
{
    dgx_tcl_ble_characteristic_t *characteristic = arg;
    dgx_tcl_ble_server_t *server = characteristic->service->server;
    int result = 0;
    pthread_mutex_lock(&server->lock);
    if (!characteristic_active(characteristic)) result = BLE_ATT_ERR_UNLIKELY;
    else if (context->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        if (os_mbuf_append(context->om, characteristic->value, characteristic->size)) result = BLE_ATT_ERR_INSUFFICIENT_RES;
    } else if (context->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        size_t size = OS_MBUF_PKTLEN(context->om);
        uint16_t copied;
        if (size > characteristic->capacity) result = BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        else if (ble_hs_mbuf_to_flat(context->om, characteristic->value, size, &copied)) result = BLE_ATT_ERR_UNLIKELY;
        else {
            characteristic->size = copied;
            if (characteristic->events) {
                char count[16];
                int length = snprintf(count, sizeof count, "%u", (unsigned)copied);
                const char *args[] = {count};
                const size_t lengths[] = {(size_t)length};
                dgx_tcl_method_post(server->tcl, characteristic, "on_write", args, lengths, 1);
            }
        }
    } else result = BLE_ATT_ERR_UNLIKELY;
    pthread_mutex_unlock(&server->lock);
    return result;
}

/* Frees destroyed characteristics, and destroyed services left without
 * characteristics, once no GATT table refers to them. Called with the
 * server lock held. */
static void prune_destroyed(dgx_tcl_ble_server_t *server)
{
    if (server->definitions || atomic_load(&server->started)) return;
    for (dgx_tcl_ble_service_t **link = &server->services; *link;) {
        dgx_tcl_ble_service_t *service = *link;
        for (dgx_tcl_ble_characteristic_t **chr_link = &service->characteristics; *chr_link;) {
            dgx_tcl_ble_characteristic_t *chr = *chr_link;
            if (chr->active) {
                chr_link = &chr->next;
                continue;
            }
            *chr_link = chr->next;
            free(chr);
        }
        if (service->active || service->characteristics) {
            link = &service->next;
            continue;
        }
        *link = service->next;
        free(service);
    }
}

static void clear_definitions(dgx_tcl_ble_server_t *server)
{
    if (!server->definitions) return;
    for (struct ble_gatt_svc_def *def = server->definitions; def->type; ++def) free((void *)def->characteristics);
    free(server->definitions);
    server->definitions = NULL;
}

static esp_err_t make_definitions(dgx_tcl_ble_server_t *server)
{
    size_t count = 0;
    for (dgx_tcl_ble_service_t *service = server->services; service; service = service->next)
        if (service->active) ++count;
    server->definitions = calloc(count + 1, sizeof *server->definitions);
    if (!server->definitions) return ESP_ERR_NO_MEM;
    struct ble_gatt_svc_def *def = server->definitions;
    for (dgx_tcl_ble_service_t *service = server->services; service; service = service->next) {
        if (!service->active) continue;
        size_t n = 0;
        for (dgx_tcl_ble_characteristic_t *chr = service->characteristics; chr; chr = chr->next)
            if (chr->active) ++n;
        struct ble_gatt_chr_def *chars = calloc(n + 1, sizeof *chars);
        if (!chars) {
            clear_definitions(server);
            return ESP_ERR_NO_MEM;
        }
        def->type = BLE_GATT_SVC_TYPE_PRIMARY;
        def->uuid = &service->uuid.u;
        def->characteristics = chars;
        for (dgx_tcl_ble_characteristic_t *chr = service->characteristics; chr; chr = chr->next) {
            if (!chr->active) continue;
            chr->handle = 0;
            *chars++ = (struct ble_gatt_chr_def){.uuid = &chr->uuid.u, .access_cb = access_characteristic,
                .arg = chr, .flags = chr->flags, .val_handle = &chr->handle};
        }
        ++def;
    }
    return ESP_OK;
}

static int gap_event(struct ble_gap_event *event, void *arg);

static int advertise(dgx_tcl_ble_server_t *server)
{
    if (!atomic_load(&server->running)) return 0;
    struct ble_hs_adv_fields fields = {.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .name = (const uint8_t *)server->name, .name_len = strlen(server->name), .name_is_complete = 1};
    int rc = ble_gap_adv_set_fields(&fields);
    if (!rc) {
        struct ble_gap_adv_params params = {.conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN};
        rc = ble_gap_adv_start(server->address_type, NULL, BLE_HS_FOREVER, &params, gap_event, server);
    }
    atomic_store(&server->advertising, rc == 0);
    if (rc) ESP_LOGE("tcl_ble", "advertising: %d", rc);
    return rc;
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    dgx_tcl_ble_server_t *server = arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        atomic_store(&server->connected, event->connect.status == 0);
        atomic_store(&server->advertising, false);
        if (event->connect.status) advertise(server);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        atomic_store(&server->connected, false);
        advertise(server);
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        atomic_store(&server->advertising, false);
        if (!atomic_load(&server->connected)) advertise(server);
        break;
    default: break;
    }
    return 0;
}

static void host_sync(void)
{
    dgx_tcl_ble_server_t *server = current_server;
    int rc = ble_hs_id_infer_auto(0, &server->address_type);
    if (!rc) rc = advertise(server);
    atomic_store(&server->startup_error, rc);
    atomic_store(&server->synced, true);
}

static void host_reset(int reason)
{
    dgx_tcl_ble_server_t *server = current_server;
    atomic_store(&server->connected, false);
    atomic_store(&server->advertising, false);
    /* The host syncs with the controller again; a stop must wait for it. */
    atomic_store(&server->synced, false);
}

static void host_task(void *arg)
{
    dgx_tcl_ble_server_t *server = current_server;
    nimble_port_run();
    xSemaphoreGive(server->stopped);
    /* Not nimble_port_freertos_deinit(): it deletes the task named by a handle
     * the next start may already have replaced with its own host task. */
    vTaskDelete(NULL);
}

static esp_err_t stop_server(dgx_tcl_ble_server_t *server)
{
    atomic_store(&server->running, false);
    if (atomic_load(&server->started)) {
        /* ble_hs_start() turns the host on, then talks to the controller in
         * ble_hs_sync(), which uses the host timer. A stop in that window
         * tears the timer down under it, and the host task crashes. Let the
         * start finish first; the sync callback ends it. */
        for (int64_t deadline = esp_timer_get_time() + 3000000;
             !atomic_load(&server->synced) && esp_timer_get_time() < deadline;)
            vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
        /* The host task turns the host on only when it runs its start
         * events; until then a stop request reports that the host is off.
         * Retry for a bounded time so a start that was cancelled at once
         * still stops the host that is about to come up. */
        int rc = nimble_port_stop();
        for (int64_t deadline = esp_timer_get_time() + 2000000; rc == BLE_HS_EALREADY && esp_timer_get_time() < deadline;) {
            vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
            rc = nimble_port_stop();
        }
        if (rc) return ESP_FAIL;
        xSemaphoreTake(server->stopped, portMAX_DELAY);
        atomic_store(&server->started, false);
    }
    if (atomic_load(&server->broken)) return ESP_FAIL;
    if (server->initialized) {
        esp_err_t err = nimble_port_deinit();
        if (err != ESP_OK) {
            atomic_store(&server->advertising, false);
            atomic_store(&server->connected, false);
            atomic_store(&server->broken, true);
            return err;
        }
        server->initialized = false;
    }
    atomic_store(&server->advertising, false);
    atomic_store(&server->connected, false);
    pthread_mutex_lock(&server->lock);
    clear_definitions(server);
    prune_destroyed(server);
    pthread_mutex_unlock(&server->lock);
    return ESP_OK;
}

static void release_server(dgx_tcl_ble_server_t *server)
{
    if (atomic_fetch_sub(&server->refs, 1) != 1) return;
    if (server->initialized) {
        ESP_LOGE("tcl_ble", "host still initialized");
        return;
    }
    dgx_tcl_ble_service_t *service = server->services;
    while (service) {
        dgx_tcl_ble_service_t *next = service->next;
        dgx_tcl_ble_characteristic_t *chr = service->characteristics;
        while (chr) {
            dgx_tcl_ble_characteristic_t *next_chr = chr->next;
            free(chr);
            chr = next_chr;
        }
        free(service);
        service = next;
    }
    clear_definitions(server);
    if (server->stopped) vSemaphoreDelete(server->stopped);
    pthread_mutex_destroy(&server->lock);
    pthread_mutex_destroy(&server->operation);
    if (server->worker) extra_io_release(server->worker);
    pthread_mutex_lock(&global_lock);
    if (current_server == server) current_server = NULL;
    pthread_mutex_unlock(&global_lock);
    free(server);
}

static void cleanup_server(extra_io_work_t *work)
{
    dgx_tcl_ble_server_t *server = (dgx_tcl_ble_server_t *)work;
    pthread_mutex_lock(&server->operation);
    if (stop_server(server) != ESP_OK) ESP_LOGE("tcl_ble", "stop failed");
    pthread_mutex_unlock(&server->operation);
    release_server(server);
}

void dgx_tcl_ble_server_free(dgx_tcl_ble_server_t *server)
{
    pthread_mutex_lock(&server->lock);
    atomic_store(&server->closing, true);
    pthread_mutex_unlock(&server->lock);
    extra_io_enqueue(server->worker, &server->cleanup);
}

void dgx_tcl_ble_service_free(dgx_tcl_ble_service_t *service)
{
    dgx_tcl_ble_server_t *server = service->server;
    pthread_mutex_lock(&server->lock);
    service->active = false;
    if (!atomic_load(&server->busy)) prune_destroyed(server);
    pthread_mutex_unlock(&server->lock);
    release_server(server);
}

void dgx_tcl_ble_characteristic_free(dgx_tcl_ble_characteristic_t *characteristic)
{
    dgx_tcl_ble_server_t *server = characteristic->service->server;
    pthread_mutex_lock(&server->lock);
    characteristic->active = false;
    if (!atomic_load(&server->busy)) prune_destroyed(server);
    pthread_mutex_unlock(&server->lock);
    release_server(server);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_server_new(dgx_tcl_call_t *call, dgx_tcl_str_t name)
{
    if (!name.len || name.len > 26 || memchr(name.text, '\0', name.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&global_lock);
    if (current_server) {
        pthread_mutex_unlock(&global_lock);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    dgx_tcl_ble_server_t *server = calloc(1, sizeof *server);
    if (!server || pthread_mutex_init(&server->lock, NULL) != 0) {
        free(server);
        pthread_mutex_unlock(&global_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    if (pthread_mutex_init(&server->operation, NULL) != 0) {
        pthread_mutex_destroy(&server->lock);
        free(server);
        pthread_mutex_unlock(&global_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    server->cleanup.run = cleanup_server;
    memcpy(server->name, name.text, name.len);
    server->tcl = call->tcl;
    atomic_init(&server->refs, 1);
    atomic_init(&server->closing, false);
    atomic_init(&server->busy, false);
    atomic_init(&server->started, false);
    atomic_init(&server->running, false);
    atomic_init(&server->connected, false);
    atomic_init(&server->advertising, false);
    atomic_init(&server->startup_error, 0);
    atomic_init(&server->synced, false);
    atomic_init(&server->broken, false);
    server->stopped = xSemaphoreCreateBinary();
    server->worker = extra_io_acquire_network();
    bool ready = server->stopped && server->worker;
    if (ready) current_server = server;
    pthread_mutex_unlock(&global_lock);
    if (!ready) {
        release_server(server);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    return dgx_tcl_return_instance(call, server);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_service_new(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *server, dgx_tcl_str_t uuid)
{
    /* -server is an option; left out, it gives no server. */
    if (!server) return extra_error(call, ESP_ERR_INVALID_ARG);
    /* A server whose host could not be deinitialized takes no new entries:
     * they could never be freed before a restart. */
    if (atomic_load(&server->closing) || atomic_load(&server->busy) || atomic_load(&server->started) ||
        atomic_load(&server->broken)) return extra_error(call, ESP_ERR_INVALID_STATE);
    ble_uuid_any_t parsed;
    esp_err_t err = parse_uuid(uuid, &parsed);
    if (err != ESP_OK) return extra_error(call, err);
    for (dgx_tcl_ble_service_t *other = server->services; other; other = other->next)
        if (other->active && !ble_uuid_cmp(&other->uuid.u, &parsed.u)) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_ble_service_t *service = calloc(1, sizeof *service);
    if (!service) return extra_error(call, ESP_ERR_NO_MEM);
    service->server = server;
    service->uuid = parsed;
    service->active = true;
    service->next = server->services;
    server->services = service;
    atomic_fetch_add(&server->refs, 1);
    return dgx_tcl_return_instance(call, service);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_characteristic_new(dgx_tcl_call_t *call, dgx_tcl_ble_service_t *service,
    dgx_tcl_str_t uuid, bool read, bool write, bool notify, bool events, int32_t max_size, dgx_tcl_bytes_t value)
{
    /* -service is an option; left out, it gives no service. */
    if (!service) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_ble_server_t *server = service->server;
    if (!service_active(service) || atomic_load(&server->busy) || atomic_load(&server->started) ||
        atomic_load(&server->broken)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if ((!read && !write) || (notify && !read) || (events && !write) || max_size <= 0 || max_size > 512 ||
        value.len > (size_t)max_size) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (events && !call->tcl->config.ring) return dgx_tcl_error(call, DGX_TCL_LIT("BLE write events need a Tcl message ring"));
    ble_uuid_any_t parsed;
    esp_err_t err = parse_uuid(uuid, &parsed);
    if (err != ESP_OK) return extra_error(call, err);
    for (dgx_tcl_ble_characteristic_t *other = service->characteristics; other; other = other->next)
        if (other->active && !ble_uuid_cmp(&other->uuid.u, &parsed.u)) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_ble_characteristic_t *chr = calloc(1, sizeof *chr + max_size);
    if (!chr) return extra_error(call, ESP_ERR_NO_MEM);
    chr->service = service;
    chr->uuid = parsed;
    chr->flags = (read ? BLE_GATT_CHR_F_READ : 0) | (write ? BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP : 0) |
        (notify ? BLE_GATT_CHR_F_NOTIFY : 0);
    chr->active = true;
    chr->events = events;
    chr->capacity = max_size;
    chr->size = value.len;
    if (value.len) memcpy(chr->value, value.data, value.len);
    chr->next = service->characteristics;
    service->characteristics = chr;
    atomic_fetch_add(&server->refs, 1);
    return dgx_tcl_return_instance(call, chr);
}

static void release_job(void *object)
{
    dgx_tcl_ble_server_t *server = object;
    atomic_store(&server->busy, false);
    release_server(server);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *server, extra_io_run_t run, int32_t timeout)
{
    if (atomic_load(&server->busy) || atomic_load(&server->closing)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("BLE operation requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_store(&server->busy, true);
    atomic_fetch_add(&server->refs, 1);
    job->object = server;
    job->run = run;
    job->release = release_job;
    job->timeout = timeout;
    return extra_io_submit(call, server->worker, job);
}

static esp_err_t start_server(extra_io_job_t *job)
{
    dgx_tcl_ble_server_t *server = job->object;
    /* A stop that could not deinitialize the host leaves it initialized:
     * the server cannot start again until the chip restarts. */
    if (atomic_load(&job->cancelled) || atomic_load(&server->closing) || server->initialized) return ESP_ERR_INVALID_STATE;
    pthread_mutex_lock(&server->lock);
    esp_err_t err = make_definitions(server);
    pthread_mutex_unlock(&server->lock);
    if (err != ESP_OK) return err;
    err = nvs_flash_init();
    if (err == ESP_OK) err = nimble_port_init();
    if (err == ESP_OK) {
        server->initialized = true;
        ble_svc_gap_init();
        ble_svc_gatt_init();
        int rc = ble_svc_gap_device_name_set(server->name);
        if (!rc) rc = ble_gatts_count_cfg(server->definitions);
        if (!rc) rc = ble_gatts_add_svcs(server->definitions);
        if (rc) err = ESP_FAIL;
    }
    if (err != ESP_OK) {
        stop_server(server);
        return err;
    }
    atomic_store(&server->startup_error, 0);
    atomic_store(&server->synced, false);
    atomic_store(&server->running, true);
    ble_hs_cfg.sync_cb = host_sync;
    ble_hs_cfg.reset_cb = host_reset;
    /* The parameters of nimble_port_freertos_init(), which ignores whether the
     * task was created: without its task the host never starts, a stop finds
     * it off, and the server would stay initialized for good. */
    if (xTaskCreatePinnedToCore(host_task, "nimble_host", NIMBLE_HS_STACK_SIZE, NULL, configMAX_PRIORITIES - 4, NULL,
            NIMBLE_CORE) != pdPASS) {
        atomic_store(&server->running, false);
        stop_server(server);
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&server->started, true);
    int64_t deadline = esp_timer_get_time() + (int64_t)job->timeout * 1000;
    while (!atomic_load(&job->cancelled) && !atomic_load(&server->closing) && esp_timer_get_time() < deadline) {
        if (atomic_load(&server->advertising) || atomic_load(&server->connected)) return ESP_OK;
        if (atomic_load(&server->startup_error)) {err = ESP_FAIL; break;}
        vTaskDelay(pdMS_TO_TICKS(20) ? pdMS_TO_TICKS(20) : 1);
    }
    stop_server(server);
    return err == ESP_OK ? ESP_ERR_TIMEOUT : err;
}

static esp_err_t run_start(extra_io_job_t *job)
{
    dgx_tcl_ble_server_t *server = job->object;
    pthread_mutex_lock(&server->operation);
    esp_err_t err = start_server(job);
    pthread_mutex_unlock(&server->operation);
    return err;
}

static esp_err_t run_stop(extra_io_job_t *job)
{
    dgx_tcl_ble_server_t *server = job->object;
    pthread_mutex_lock(&server->operation);
    esp_err_t err = stop_server(server);
    pthread_mutex_unlock(&server->operation);
    return err;
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_server_start(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *self, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (timeout <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->started)) return extra_error(call, ESP_ERR_INVALID_STATE);
    return submit(call, self, run_start, timeout);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_server_stop(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *self)
{
    if (call->entry) return extra_io_resume(call);
    if (!atomic_load(&self->started)) return extra_error(call, ESP_ERR_INVALID_STATE);
    return submit(call, self, run_stop, 0);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_server_connected(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->connected));
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_server_advertising(dgx_tcl_call_t *call, dgx_tcl_ble_server_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->advertising));
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_characteristic_get(dgx_tcl_call_t *call, dgx_tcl_ble_characteristic_t *self)
{
    dgx_tcl_ble_server_t *server = self->service->server;
    pthread_mutex_lock(&server->lock);
    dgx_tcl_status_t result = characteristic_active(self) ? dgx_tcl_return_bytes(call, self->value, self->size) : extra_error(call, ESP_ERR_INVALID_STATE);
    pthread_mutex_unlock(&server->lock);
    return result;
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_characteristic_set(dgx_tcl_call_t *call, dgx_tcl_ble_characteristic_t *self, dgx_tcl_bytes_t value)
{
    if (value.len > self->capacity) return extra_error(call, ESP_ERR_INVALID_SIZE);
    dgx_tcl_ble_server_t *server = self->service->server;
    pthread_mutex_lock(&server->lock);
    bool active = characteristic_active(self);
    if (active) {
        if (value.len) memcpy(self->value, value.data, value.len);
        self->size = value.len;
    }
    pthread_mutex_unlock(&server->lock);
    return active ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
}

dgx_tcl_status_t dgx_tcl_ble_gatt_ble_characteristic_notify(dgx_tcl_call_t *call, dgx_tcl_ble_characteristic_t *self)
{
    dgx_tcl_ble_server_t *server = self->service->server;
    if (!characteristic_active(self) || atomic_load(&server->busy) || !atomic_load(&server->started) ||
        !(self->flags & BLE_GATT_CHR_F_NOTIFY) || !self->handle) return extra_error(call, ESP_ERR_INVALID_STATE);
    ble_gatts_chr_updated(self->handle);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_ble_gatt_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_ble_gatt_commands, NULL);
}
