#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "os/os_mbuf.h"
#include "io.h"
#include "ble_host.h"
#include "extra_ble_client_tcl.h"

#define SCAN_DEVICES 64
#define SCAN_UUIDS 4
#define CCCD_UUID 0x2902
#define NO_CONNECTION BLE_HS_CONN_HANDLE_NONE

typedef struct {
    ble_addr_t address;
    int8_t rssi;
    uint8_t name_len;
    uint8_t uuid_count;
    /* The service of -service was among the advertised UUIDs, even past
     * the ones kept for the result. */
    bool service_seen;
    char name[32];
    ble_uuid_any_t uuids[SCAN_UUIDS];
} scan_device_t;

typedef struct {
    ble_uuid_any_t uuid;
    uint16_t start;
    uint16_t end;
} remote_service_t;

typedef struct {
    ble_uuid_any_t service;
    ble_uuid_any_t uuid;
    size_t service_index;
    uint16_t definition;
    uint16_t value;
    uint16_t end;
    uint16_t cccd;
    uint8_t properties;
} remote_characteristic_t;

typedef enum { EVENT_NOTIFICATION, EVENT_DISCONNECTED } event_type_t;

/* What the operation in progress waits for: an event of GAP ends only an
 * operation of its kind, so a late event of a scan cannot end a connect. */
typedef enum { OP_NONE, OP_SCAN, OP_CONNECT, OP_DISCONNECT, OP_GATT } op_kind_t;

typedef struct {
    event_type_t type;
    int reason;
    bool indication;
    ble_uuid_any_t service;
    ble_uuid_any_t uuid;
    size_t size;
    uint8_t bytes[];
} client_event_t;

typedef struct {
    ble_uuid_any_t service;
    ble_uuid_any_t uuid;
    int32_t argument;
    bool flag;
    size_t size;
    uint8_t data[];
} client_request_t;

typedef struct {
    int32_t limit;
    bool active;
    bool by_service;
    uint8_t name_len;
    char name[32];
    ble_uuid_any_t service;
} scan_request_t;

/* What a scan hands to the script: the job keeps it, not the client. */
typedef struct {
    uint32_t count;
    scan_device_t devices[];
} scan_result_t;

struct dgx_tcl_ble_client {
    extra_io_work_t cleanup;
    extra_io_worker_t *worker;
    dgx_tcl_t *tcl;
    ble_host_owner_t owner;
    /* Guards the operation in progress against the host task's callbacks,
     * and the posting of notifications against the destruction. */
    pthread_mutex_t lock;
    /* The network worker has several tasks: a job and the destruction may
     * run at the same time; this keeps them one at a time. */
    pthread_mutex_t operation;
    SemaphoreHandle_t done;
    QueueHandle_t events;
    atomic_uint refs;
    atomic_uint lost;
    atomic_bool closing;
    atomic_bool busy;
    atomic_bool connected;
    atomic_int sync_error;
    atomic_uint conn;
    bool initialized;
    bool notify;
    uint8_t address_type;
    size_t max_value;
    /* The procedure in progress. Callbacks of GATT carry the number of the
     * operation that started them: one that comes after its operation was
     * given up, for example after its timeout, finds another number and
     * changes nothing. */
    bool active;
    op_kind_t kind;
    uint32_t sequence;
    int status;
    size_t received;
    uint8_t *value;
    /* Discovery of the connected server. */
    remote_service_t *services;
    size_t service_count;
    size_t service_capacity;
    remote_characteristic_t *characteristics;
    size_t characteristic_count;
    size_t characteristic_capacity;
    size_t walk;
    /* Scanning, filled while a scan runs. */
    scan_device_t *devices;
    size_t device_count;
    scan_request_t filter;
};

/* The client that owns the stack, for the callbacks of GATT: they carry
 * only the number of their operation. One client exists at a time. */
static pthread_mutex_t clients = PTHREAD_MUTEX_INITIALIZER;
static dgx_tcl_ble_client_t *current;

static void *token(uint32_t sequence)
{
    return (void *)(uintptr_t)sequence;
}

/* The client whose operation in progress is the one numbered by arg, with
 * its lock held; NULL when that operation is over. */
static dgx_tcl_ble_client_t *operation_of(void *arg)
{
    pthread_mutex_lock(&clients);
    dgx_tcl_ble_client_t *client = current;
    if (client) pthread_mutex_lock(&client->lock);
    pthread_mutex_unlock(&clients);
    if (!client) return NULL;
    if (client->active && client->kind == OP_GATT && client->sequence == (uint32_t)(uintptr_t)arg) return client;
    pthread_mutex_unlock(&client->lock);
    return NULL;
}

static dgx_tcl_ble_client_t *client_now(void)
{
    pthread_mutex_lock(&clients);
    dgx_tcl_ble_client_t *client = current;
    pthread_mutex_unlock(&clients);
    return client;
}

static bool uuid_from_text(dgx_tcl_str_t text, ble_uuid_any_t *uuid)
{
    char buffer[40];
    if (!text.len || text.len >= sizeof buffer || memchr(text.text, '\0', text.len)) return false;
    memcpy(buffer, text.text, text.len);
    buffer[text.len] = '\0';
    return ble_uuid_from_str(uuid, buffer) == 0;
}

static dgx_tcl_status_t append_uuid(dgx_tcl_call_t *call, const ble_uuid_any_t *uuid)
{
    char text[BLE_UUID_STR_LEN];
    ble_uuid_to_str(&uuid->u, text);
    return dgx_tcl_append_str(call, text, strlen(text));
}

static uint16_t conn_of(dgx_tcl_ble_client_t *client)
{
    return (uint16_t)atomic_load(&client->conn);
}

/* Operations: one at a time, started in a worker task and ended by a
 * callback in the host task. */

static uint32_t begin(dgx_tcl_ble_client_t *client, op_kind_t kind)
{
    pthread_mutex_lock(&client->lock);
    client->active = true;
    client->kind = kind;
    client->status = 0;
    client->received = 0;
    uint32_t sequence = ++client->sequence;
    xSemaphoreTake(client->done, 0);
    pthread_mutex_unlock(&client->lock);
    return sequence;
}

static void finish_locked(dgx_tcl_ble_client_t *client, int status)
{
    if (!client->active) return;
    client->active = false;
    client->kind = OP_NONE;
    client->status = status;
    xSemaphoreGive(client->done);
}

static void finish(dgx_tcl_ble_client_t *client, int status)
{
    pthread_mutex_lock(&client->lock);
    finish_locked(client, status);
    pthread_mutex_unlock(&client->lock);
}

static esp_err_t status_error(int status)
{
    if (status && status != BLE_HS_ETIMEOUT) ESP_LOGW("tcl_ble", "client: NimBLE status %d", status);
    switch (status) {
    case 0: return ESP_OK;
    case BLE_HS_ETIMEOUT: return ESP_ERR_TIMEOUT;
    case BLE_HS_ENOMEM: return ESP_ERR_NO_MEM;
    case BLE_HS_ENOTCONN: case BLE_HS_EALREADY: case BLE_HS_EBUSY: return ESP_ERR_INVALID_STATE;
    case BLE_HS_EINVAL: return ESP_ERR_INVALID_ARG;
    default: return ESP_FAIL;
    }
}

static void wait_disconnected(dgx_tcl_ble_client_t *client, int64_t us)
{
    for (int64_t limit = esp_timer_get_time() + us; atomic_load(&client->connected) && esp_timer_get_time() < limit;)
        vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
}

/* Waits for the operation begun; gives it up on the deadline, on a cancel
 * or on destruction, and then its late callback is ignored. */
static esp_err_t await(dgx_tcl_ble_client_t *client, extra_io_job_t *job, int64_t deadline)
{
    for (;;) {
        if (xSemaphoreTake(client->done, pdMS_TO_TICKS(20) ? pdMS_TO_TICKS(20) : 1) == pdTRUE) {
            pthread_mutex_lock(&client->lock);
            int status = client->status;
            pthread_mutex_unlock(&client->lock);
            /* NimBLE ends the procedures of a lost connection before it
             * reports the loss: wait for the report, so the script that sees
             * the call fail finds the disconnected event queued. */
            if (status == BLE_HS_ENOTCONN) wait_disconnected(client, 500000);
            return status_error(status);
        }
        bool stop = atomic_load(&job->cancelled) || atomic_load(&client->closing);
        if (stop || esp_timer_get_time() >= deadline) {
            pthread_mutex_lock(&client->lock);
            bool ended = !client->active;
            client->active = false;
            client->kind = OP_NONE;
            int status = client->status;
            pthread_mutex_unlock(&client->lock);
            if (ended) {
                xSemaphoreTake(client->done, 0);
                return status_error(status);
            }
            return stop ? ESP_ERR_INVALID_STATE : ESP_ERR_TIMEOUT;
        }
    }
}

static int64_t deadline_of(int32_t timeout)
{
    return timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
}

/* Events. */

static void queue_event(dgx_tcl_ble_client_t *client, client_event_t *event)
{
    static const char *const names[] = {"notification", "disconnected"};
    /* The name is taken first: once queued, the event may be taken and
     * freed by wait at once. */
    const char *name = names[event->type];
    if (xQueueSend(client->events, &event, 0) != pdTRUE) {
        atomic_fetch_add(&client->lost, 1);
        free(event);
        return;
    }
    if (!client->notify) return;
    /* The destruction sets closing under this lock: after it, nothing is
     * posted for the object, as the interpreter requires before it lets the
     * object go. */
    pthread_mutex_lock(&client->lock);
    if (!atomic_load(&client->closing)) dgx_tcl_method_post(client->tcl, client, "on_event", &name, NULL, 1);
    pthread_mutex_unlock(&client->lock);
}

static void queue_disconnected(dgx_tcl_ble_client_t *client, int reason)
{
    client_event_t *event = calloc(1, sizeof *event);
    if (!event) {
        atomic_fetch_add(&client->lost, 1);
        return;
    }
    event->type = EVENT_DISCONNECTED;
    event->reason = reason;
    queue_event(client, event);
}

static void queue_notification(dgx_tcl_ble_client_t *client, uint16_t handle, struct os_mbuf *om, bool indication)
{
    uint16_t size = OS_MBUF_PKTLEN(om);
    if (size > client->max_value) {
        atomic_fetch_add(&client->lost, 1);
        return;
    }
    client_event_t *event = calloc(1, sizeof *event + size);
    if (!event) {
        atomic_fetch_add(&client->lost, 1);
        return;
    }
    event->type = EVENT_NOTIFICATION;
    event->indication = indication;
    event->size = size;
    if (size) os_mbuf_copydata(om, 0, size, event->bytes);
    pthread_mutex_lock(&client->lock);
    bool found = false;
    for (size_t i = 0; i < client->characteristic_count; ++i) {
        if (client->characteristics[i].value == handle) {
            event->service = client->characteristics[i].service;
            event->uuid = client->characteristics[i].uuid;
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&client->lock);
    if (!found) {
        free(event);
        return;
    }
    queue_event(client, event);
}

/* Scanning. */

static scan_device_t *device_of(dgx_tcl_ble_client_t *client, const ble_addr_t *address)
{
    for (size_t i = 0; i < client->device_count; ++i)
        if (!ble_addr_cmp(&client->devices[i].address, address)) return &client->devices[i];
    if (client->device_count == SCAN_DEVICES) return NULL;
    scan_device_t *device = &client->devices[client->device_count++];
    memset(device, 0, sizeof *device);
    device->address = *address;
    return device;
}

static void add_uuid(dgx_tcl_ble_client_t *client, scan_device_t *device, const ble_uuid_t *uuid)
{
    if (client->filter.by_service && !ble_uuid_cmp(&client->filter.service.u, uuid)) device->service_seen = true;
    if (device->uuid_count == SCAN_UUIDS) return;
    for (uint8_t i = 0; i < device->uuid_count; ++i)
        if (!ble_uuid_cmp(&device->uuids[i].u, uuid)) return;
    ble_uuid_copy(&device->uuids[device->uuid_count++], uuid);
}

static bool device_matches(const scan_request_t *filter, const scan_device_t *device)
{
    if (filter->name_len && (device->name_len != filter->name_len || memcmp(device->name, filter->name, filter->name_len)))
        return false;
    return !filter->by_service || device->service_seen;
}

static size_t matching(const dgx_tcl_ble_client_t *client)
{
    size_t count = 0;
    for (size_t i = 0; i < client->device_count; ++i) count += device_matches(&client->filter, &client->devices[i]);
    return count;
}

static void scan_report(dgx_tcl_ble_client_t *client, uint32_t sequence, const ble_addr_t *address, int8_t rssi,
    const uint8_t *data, uint8_t length)
{
    struct ble_hs_adv_fields fields;
    if (ble_hs_adv_parse_fields(&fields, data, length)) return;
    pthread_mutex_lock(&client->lock);
    if (!client->active || client->kind != OP_SCAN || client->sequence != sequence || !client->devices) {
        pthread_mutex_unlock(&client->lock);
        return;
    }
    scan_device_t *device = device_of(client, address);
    if (device) {
        device->rssi = rssi;
        if (fields.name && fields.name_len && (fields.name_is_complete || !device->name_len)) {
            device->name_len = fields.name_len < sizeof device->name ? fields.name_len : sizeof device->name - 1;
            memcpy(device->name, fields.name, device->name_len);
        }
        for (int i = 0; i < fields.num_uuids16; ++i) add_uuid(client, device, &fields.uuids16[i].u);
        for (int i = 0; i < fields.num_uuids32; ++i) add_uuid(client, device, &fields.uuids32[i].u);
        for (int i = 0; i < fields.num_uuids128; ++i) add_uuid(client, device, &fields.uuids128[i].u);
        if (matching(client) >= (size_t)client->filter.limit) {
            ble_gap_disc_cancel();
            finish_locked(client, 0);
        }
    }
    pthread_mutex_unlock(&client->lock);
}

/* GAP events of the connection and of scanning. */

/* The argument is the number of the scan or connect that started the
 * procedure: an event of one given up cannot end a later one. */
static int gap_event(struct ble_gap_event *event, void *arg)
{
    dgx_tcl_ble_client_t *client = client_now();
    if (!client) return 0;
    uint32_t sequence = (uint32_t)(uintptr_t)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        scan_report(client, sequence, &event->disc.addr, event->disc.rssi, event->disc.data, event->disc.length_data);
        break;
#if MYNEWT_VAL(BLE_EXT_ADV)
    case BLE_GAP_EVENT_EXT_DISC:
        scan_report(client, sequence, &event->ext_disc.addr, event->ext_disc.rssi, event->ext_disc.data,
            event->ext_disc.length_data);
        break;
#endif
    case BLE_GAP_EVENT_DISC_COMPLETE:
        pthread_mutex_lock(&client->lock);
        if (client->active && client->kind == OP_SCAN && client->sequence == sequence) finish_locked(client, 0);
        pthread_mutex_unlock(&client->lock);
        break;
    case BLE_GAP_EVENT_CONNECT: {
        pthread_mutex_lock(&client->lock);
        bool wanted = client->active && client->kind == OP_CONNECT && client->sequence == sequence;
        if (event->connect.status == 0) {
            /* A connect given up by its timeout or its script: the
             * connection made after all is ended; one that cannot be ended
             * stays the client's, so that connected tells of it and
             * disconnect can end it. */
            if (wanted || (ble_gap_terminate(event->connect.conn_handle, BLE_ERR_REM_USER_CONN_TERM) &&
                           !atomic_load(&client->connected))) {
                atomic_store(&client->conn, event->connect.conn_handle);
                atomic_store(&client->connected, true);
            }
        }
        if (wanted) finish_locked(client, event->connect.status);
        pthread_mutex_unlock(&client->lock);
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT: {
        if (event->disconnect.conn.conn_handle != conn_of(client)) break;
        bool was = atomic_exchange(&client->connected, false);
        atomic_store(&client->conn, NO_CONNECTION);
        /* The event is queued before the operation ends, so a script that
         * sees its call fail finds the event already there. */
        if (was) queue_disconnected(client, event->disconnect.reason);
        pthread_mutex_lock(&client->lock);
        /* A procedure waiting for the server ends with the connection; a
         * disconnect asked for ends with it as it should. */
        if (client->active && client->kind != OP_SCAN)
            finish_locked(client, client->kind == OP_DISCONNECT ? 0 : BLE_HS_ENOTCONN);
        pthread_mutex_unlock(&client->lock);
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (event->notify_rx.conn_handle == conn_of(client))
            queue_notification(client, event->notify_rx.attr_handle, event->notify_rx.om, event->notify_rx.indication);
        break;
    default: break;
    }
    return 0;
}

/* The host. */

static void host_sync(void *context)
{
    dgx_tcl_ble_client_t *client = context;
    atomic_store(&client->sync_error, ble_hs_id_infer_auto(0, &client->address_type));
}

static void host_reset(void *context, int reason)
{
    dgx_tcl_ble_client_t *client = context;
    atomic_store(&client->conn, NO_CONNECTION);
    if (atomic_exchange(&client->connected, false)) queue_disconnected(client, reason);
    finish(client, BLE_HS_ENOTCONN);
}

static esp_err_t start_host(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    if (client->initialized) return ble_host_synced() && !atomic_load(&client->sync_error) ? ESP_OK : ESP_ERR_INVALID_STATE;
    esp_err_t err = ble_host_init();
    if (err != ESP_OK) return err;
    client->initialized = true;
    atomic_store(&client->sync_error, 0);
    err = ble_host_start();
    if (err == ESP_OK) {
        int64_t deadline = esp_timer_get_time() + 5000000;
        while (!ble_host_synced() && esp_timer_get_time() < deadline && !atomic_load(&job->cancelled) &&
               !atomic_load(&client->closing))
            vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
        if (!ble_host_synced()) err = ESP_ERR_TIMEOUT;
        else if (atomic_load(&client->sync_error)) err = ESP_FAIL;
    }
    if (err != ESP_OK && ble_host_stop() == ESP_OK) client->initialized = false;
    return err;
}

static esp_err_t stop_host(dgx_tcl_ble_client_t *client)
{
    if (!client->initialized) return ESP_OK;
    if (atomic_load(&client->connected)) {
        ble_gap_terminate(conn_of(client), BLE_ERR_REM_USER_CONN_TERM);
        wait_disconnected(client, 1000000);
    }
    ble_gap_disc_cancel();
    ble_gap_conn_cancel();
    esp_err_t err = ble_host_stop();
    if (err == ESP_OK) {
        client->initialized = false;
        atomic_store(&client->connected, false);
    }
    return err;
}

/* Lifetime. */

static void clear_discovery(dgx_tcl_ble_client_t *client)
{
    pthread_mutex_lock(&client->lock);
    free(client->services);
    free(client->characteristics);
    client->services = NULL;
    client->characteristics = NULL;
    client->service_count = client->service_capacity = 0;
    client->characteristic_count = client->characteristic_capacity = 0;
    pthread_mutex_unlock(&client->lock);
}

static void release_client(dgx_tcl_ble_client_t *client)
{
    if (atomic_fetch_sub(&client->refs, 1) != 1) return;
    if (client->initialized) {
        ESP_LOGE("tcl_ble", "host still initialized");
        return;
    }
    pthread_mutex_lock(&clients);
    if (current == client) current = NULL;
    pthread_mutex_unlock(&clients);
    clear_discovery(client);
    free(client->devices);
    free(client->value);
    if (client->events) {
        client_event_t *event;
        while (xQueueReceive(client->events, &event, 0) == pdTRUE) free(event);
        vQueueDelete(client->events);
    }
    if (client->done) vSemaphoreDelete(client->done);
    pthread_mutex_destroy(&client->lock);
    pthread_mutex_destroy(&client->operation);
    if (client->worker) extra_io_release(client->worker);
    ble_host_unclaim(&client->owner);
    free(client);
}

static void cleanup_client(extra_io_work_t *work)
{
    dgx_tcl_ble_client_t *client = (dgx_tcl_ble_client_t *)work;
    pthread_mutex_lock(&client->operation);
    /* A host that does not sync cannot be stopped safely; it may sync
     * later, so the stop is tried again before the client gives up. */
    for (int attempt = 0; stop_host(client) != ESP_OK; ++attempt) {
        if (attempt == 10 || ble_host_broken()) {
            ESP_LOGE("tcl_ble", "stop failed");
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    pthread_mutex_unlock(&client->operation);
    release_client(client);
}

void dgx_tcl_ble_client_free(dgx_tcl_ble_client_t *client)
{
    pthread_mutex_lock(&client->lock);
    atomic_store(&client->closing, true);
    pthread_mutex_unlock(&client->lock);
    extra_io_enqueue(client->worker, &client->cleanup);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_new(dgx_tcl_call_t *call, int32_t queue, int32_t max_value, bool notify)
{
    if (queue < 1 || queue > 256 || max_value < 1 || max_value > 512) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (notify && !call->tcl->config.ring) return dgx_tcl_error(call, DGX_TCL_LIT("BLE client notifications need a message ring"));
    dgx_tcl_ble_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    client->owner = (ble_host_owner_t){.sync = host_sync, .reset = host_reset, .context = client};
    esp_err_t claimed = ble_host_claim(&client->owner);
    if (claimed != ESP_OK) {
        free(client);
        return extra_error(call, claimed);
    }
    bool locks = pthread_mutex_init(&client->lock, NULL) == 0;
    if (locks && pthread_mutex_init(&client->operation, NULL) != 0) {
        pthread_mutex_destroy(&client->lock);
        locks = false;
    }
    if (!locks) {
        ble_host_unclaim(&client->owner);
        free(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    client->cleanup.run = cleanup_client;
    client->tcl = call->tcl;
    client->notify = notify;
    client->max_value = max_value;
    atomic_init(&client->refs, 1);
    atomic_init(&client->lost, 0);
    atomic_init(&client->closing, false);
    atomic_init(&client->busy, false);
    atomic_init(&client->connected, false);
    atomic_init(&client->sync_error, 0);
    atomic_init(&client->conn, NO_CONNECTION);
    client->done = xSemaphoreCreateBinary();
    client->events = xQueueCreate(queue, sizeof(client_event_t *));
    client->value = malloc(max_value);
    client->worker = extra_io_acquire_network();
    if (!client->done || !client->events || !client->value || !client->worker) {
        release_client(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    pthread_mutex_lock(&clients);
    current = client;
    pthread_mutex_unlock(&clients);
    return dgx_tcl_return_instance(call, client);
}

/* Jobs. */

static void release_job(void *object)
{
    dgx_tcl_ble_client_t *client = object;
    atomic_store(&client->busy, false);
    release_client(client);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *client, extra_io_job_t *job,
    extra_io_run_t run, int32_t timeout)
{
    if (atomic_load(&client->busy) || atomic_load(&client->closing)) {
        free(job);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (call->tcl->lights) {
        free(job);
        return dgx_tcl_error(call, DGX_TCL_LIT("BLE operation requires a script that can wait"));
    }
    atomic_store(&client->busy, true);
    atomic_fetch_add(&client->refs, 1);
    job->object = client;
    job->run = run;
    job->release = release_job;
    job->timeout = timeout;
    return extra_io_submit(call, client->worker, job);
}

static esp_err_t locked(extra_io_job_t *job, esp_err_t (*body)(dgx_tcl_ble_client_t *, extra_io_job_t *))
{
    dgx_tcl_ble_client_t *client = job->object;
    pthread_mutex_lock(&client->operation);
    esp_err_t err = atomic_load(&client->closing) || atomic_load(&job->cancelled) ? ESP_ERR_INVALID_STATE : body(client, job);
    pthread_mutex_unlock(&client->operation);
    return err;
}

/* scan */

static esp_err_t scan_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    esp_err_t err = start_host(client, job);
    if (err != ESP_OK) return err;
    if (atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    const scan_request_t *request = (const scan_request_t *)job->data;
    pthread_mutex_lock(&client->lock);
    client->filter = *request;
    client->device_count = 0;
    if (!client->devices) client->devices = calloc(SCAN_DEVICES, sizeof *client->devices);
    pthread_mutex_unlock(&client->lock);
    if (!client->devices) return ESP_ERR_NO_MEM;
    struct ble_gap_disc_params params = {.passive = !request->active, .filter_duplicates = 0};
    uint32_t sequence = begin(client, OP_SCAN);
    int rc = ble_gap_disc(client->address_type, job->timeout, &params, gap_event, token(sequence));
    if (rc) {
        finish(client, rc);
        return await(client, job, INT64_MAX);
    }
    err = await(client, job, esp_timer_get_time() + ((int64_t)job->timeout + 1000) * 1000);
    /* A scan the controller would not stop would refuse the next call. */
    if (ble_gap_disc_active() && ble_gap_disc_cancel() && ble_gap_disc_active()) return ESP_FAIL;
    if (err == ESP_ERR_TIMEOUT) err = ESP_OK;
    if (err != ESP_OK) return err;
    /* The result is copied into the job, which the script reads after the
     * client may be busy with another call or destroyed. */
    scan_result_t *result = (scan_result_t *)extra_io_output(job);
    result->count = 0;
    pthread_mutex_lock(&client->lock);
    for (size_t i = 0; i < client->device_count && result->count < (uint32_t)request->limit; ++i)
        if (device_matches(request, &client->devices[i])) result->devices[result->count++] = client->devices[i];
    pthread_mutex_unlock(&client->lock);
    return ESP_OK;
}

static esp_err_t run_scan(extra_io_job_t *job)
{
    return locked(job, scan_body);
}

static dgx_tcl_status_t scan_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    const scan_result_t *result = (const scan_result_t *)extra_io_output(job);
    dgx_tcl_status_t status = dgx_tcl_return_str(call, "", 0);
    for (uint32_t i = 0; status == DGX_TCL_OK && i < result->count; ++i) {
        const scan_device_t *device = &result->devices[i];
        char address[18];
        const uint8_t *a = device->address.val;
        snprintf(address, sizeof address, "%02x:%02x:%02x:%02x:%02x:%02x", a[5], a[4], a[3], a[2], a[1], a[0]);
        char services[SCAN_UUIDS * BLE_UUID_STR_LEN];
        size_t used = 0;
        for (uint8_t u = 0; u < device->uuid_count; ++u) {
            char text[BLE_UUID_STR_LEN];
            ble_uuid_to_str(&device->uuids[u].u, text);
            used += snprintf(services + used, sizeof services - used, used ? " %s" : "%s", text);
        }
        bool random = device->address.type & 1;
        if (dgx_tcl_append_str(call, address, 17) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, random ? "random" : "public", 6) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, device->rssi) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, device->name, device->name_len) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, services, used) != DGX_TCL_OK) status = DGX_TCL_ERROR;
    }
    return status;
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_scan(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, int32_t duration,
    dgx_tcl_str_t name, dgx_tcl_str_t service, int32_t limit, bool active)
{
    if (call->entry) return extra_io_resume(call);
    scan_request_t filter = {.limit = limit, .active = active, .by_service = service.len != 0, .name_len = name.len};
    if (duration < 100 || duration > 60000 || limit < 1 || limit > SCAN_DEVICES || name.len >= sizeof filter.name ||
        memchr(name.text, '\0', name.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (service.len && !uuid_from_text(service, &filter.service)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->busy) || atomic_load(&self->connected)) return extra_error(call, ESP_ERR_INVALID_STATE);
    memcpy(filter.name, name.text, name.len);
    extra_io_job_t *job = extra_io_job_new((const uint8_t *)&filter, sizeof filter,
        sizeof(scan_result_t) + (size_t)limit * sizeof(scan_device_t));
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->result = scan_result;
    return submit(call, self, job, run_scan, duration);
}

/* connect */

static int discover_descriptor(uint16_t conn, const struct ble_gatt_error *error, uint16_t value,
    const struct ble_gatt_dsc *descriptor, void *arg);

static int next_descriptors(dgx_tcl_ble_client_t *client)
{
    /* Called with the lock held: the characteristics that can notify or
     * indicate get the handle of their client configuration descriptor. */
    while (client->walk < client->characteristic_count) {
        remote_characteristic_t *c = &client->characteristics[client->walk];
        if ((c->properties & (BLE_GATT_CHR_PROP_NOTIFY | BLE_GATT_CHR_PROP_INDICATE)) && c->end > c->value)
            return ble_gattc_disc_all_dscs(conn_of(client), c->value, c->end, discover_descriptor, token(client->sequence));
        ++client->walk;
    }
    finish_locked(client, 0);
    return 0;
}

static int discover_descriptor(uint16_t conn, const struct ble_gatt_error *error, uint16_t value,
    const struct ble_gatt_dsc *descriptor, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    if (!client) return BLE_HS_EDONE;
    if (error->status == 0) {
        if (descriptor && !ble_uuid_cmp(&descriptor->uuid.u, BLE_UUID16_DECLARE(CCCD_UUID)))
            client->characteristics[client->walk].cccd = descriptor->handle;
    } else if (error->status == BLE_HS_EDONE) {
        ++client->walk;
        int rc = next_descriptors(client);
        if (rc) finish_locked(client, rc);
    } else finish_locked(client, error->status);
    pthread_mutex_unlock(&client->lock);
    return 0;
}

static int discover_characteristic(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg);

static int next_characteristics(dgx_tcl_ble_client_t *client)
{
    if (client->walk < client->service_count) {
        remote_service_t *s = &client->services[client->walk];
        return ble_gattc_disc_all_chrs(conn_of(client), s->start, s->end, discover_characteristic, token(client->sequence));
    }
    /* Each characteristic ends where the next of the same service begins;
     * the service is told by its place, so two of the same UUID stay apart. */
    for (size_t i = 0; i + 1 < client->characteristic_count; ++i) {
        remote_characteristic_t *c = &client->characteristics[i];
        if (client->characteristics[i + 1].service_index == c->service_index)
            c->end = client->characteristics[i + 1].definition - 1;
    }
    client->walk = 0;
    return next_descriptors(client);
}

static int discover_characteristic(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    if (!client) return BLE_HS_EDONE;
    int result = 0;
    if (error->status == 0 && chr) {
        if (client->characteristic_count == client->characteristic_capacity) {
            size_t capacity = client->characteristic_capacity ? client->characteristic_capacity * 2 : 16;
            void *grown = realloc(client->characteristics, capacity * sizeof *client->characteristics);
            if (!grown) {
                finish_locked(client, BLE_HS_ENOMEM);
                pthread_mutex_unlock(&client->lock);
                /* Not zero: NimBLE ends the procedure. */
                return BLE_HS_ENOMEM;
            }
            client->characteristics = grown;
            client->characteristic_capacity = capacity;
        }
        remote_characteristic_t *c = &client->characteristics[client->characteristic_count++];
        memset(c, 0, sizeof *c);
        c->service = client->services[client->walk].uuid;
        c->service_index = client->walk;
        ble_uuid_copy(&c->uuid, &chr->uuid.u);
        c->definition = chr->def_handle;
        c->value = chr->val_handle;
        c->properties = chr->properties;
        c->end = client->services[client->walk].end;
    } else if (error->status == BLE_HS_EDONE || error->status == BLE_HS_ATT_ERR(BLE_ATT_ERR_ATTR_NOT_FOUND)) {
        ++client->walk;
        int rc = next_characteristics(client);
        if (rc) finish_locked(client, rc);
    } else finish_locked(client, error->status);
    pthread_mutex_unlock(&client->lock);
    return result;
}

static int discover_service(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *service, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    if (!client) return BLE_HS_EDONE;
    if (error->status == 0 && service) {
        if (client->service_count == client->service_capacity) {
            size_t capacity = client->service_capacity ? client->service_capacity * 2 : 8;
            void *grown = realloc(client->services, capacity * sizeof *client->services);
            if (!grown) {
                finish_locked(client, BLE_HS_ENOMEM);
                pthread_mutex_unlock(&client->lock);
                return BLE_HS_ENOMEM;
            }
            client->services = grown;
            client->service_capacity = capacity;
        }
        remote_service_t *s = &client->services[client->service_count++];
        ble_uuid_copy(&s->uuid, &service->uuid.u);
        s->start = service->start_handle;
        s->end = service->end_handle;
    } else if (error->status == BLE_HS_EDONE) {
        client->walk = 0;
        int rc = next_characteristics(client);
        if (rc) finish_locked(client, rc);
    } else finish_locked(client, error->status);
    pthread_mutex_unlock(&client->lock);
    return 0;
}

static int exchanged_mtu(uint16_t conn, const struct ble_gatt_error *error, uint16_t mtu, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    if (!client) return 0;
    finish_locked(client, error->status);
    pthread_mutex_unlock(&client->lock);
    return 0;
}

static esp_err_t gatt_started(dgx_tcl_ble_client_t *client, int rc)
{
    if (rc) finish(client, rc);
    return ESP_OK;
}

static esp_err_t connect_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    esp_err_t err = start_host(client, job);
    if (err != ESP_OK) return err;
    if (atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    client_request_t *request = (client_request_t *)job->data;
    int64_t deadline = deadline_of(job->timeout);
    ble_addr_t address = {.type = request->flag ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC};
    memcpy(address.val, request->data, 6);
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    ble_att_set_preferred_mtu(request->argument);
    clear_discovery(client);
    uint32_t sequence = begin(client, OP_CONNECT);
    int rc = ble_gap_connect(client->address_type, &address, job->timeout < 0 ? BLE_HS_FOREVER : job->timeout, NULL,
        gap_event, token(sequence));
    if (rc) {
        finish(client, rc);
        await(client, job, INT64_MAX);
        return status_error(rc);
    }
    err = await(client, job, deadline);
    if (err != ESP_OK) {
        ble_gap_conn_cancel();
        return err == ESP_ERR_INVALID_STATE || err == ESP_ERR_TIMEOUT ? err : ESP_FAIL;
    }
    sequence = begin(client, OP_GATT);
    gatt_started(client, ble_gattc_exchange_mtu(conn_of(client), exchanged_mtu, token(sequence)));
    err = await(client, job, deadline);
    /* A server that refuses the exchange keeps the default MTU of 23. */
    if (err == ESP_OK || err == ESP_FAIL) {
        sequence = begin(client, OP_GATT);
        pthread_mutex_lock(&client->lock);
        rc = ble_gattc_disc_all_svcs(conn_of(client), discover_service, token(sequence));
        if (rc) finish_locked(client, rc);
        pthread_mutex_unlock(&client->lock);
        err = await(client, job, deadline);
    }
    if (err != ESP_OK && atomic_load(&client->connected)) {
        ble_gap_terminate(conn_of(client), BLE_ERR_REM_USER_CONN_TERM);
        wait_disconnected(client, 1000000);
    }
    return err;
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    return locked(job, connect_body);
}

static bool parse_address(dgx_tcl_str_t text, uint8_t out[6])
{
    if (text.len != 17) return false;
    for (int i = 0; i < 6; ++i) {
        unsigned value = 0;
        for (int k = 0; k < 2; ++k) {
            char c = text.text[i * 3 + k];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= c - '0';
            else if (c >= 'a' && c <= 'f') value |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') value |= c - 'A' + 10;
            else return false;
        }
        if (i < 5 && text.text[i * 3 + 2] != ':') return false;
        out[5 - i] = value;
    }
    return true;
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_connect(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, dgx_tcl_str_t address,
    dgx_tcl_ble_client_type_t type, int32_t timeout, int32_t mtu)
{
    if (call->entry) return extra_io_resume(call);
    uint8_t bytes[6];
    if (!parse_address(address, bytes) || timeout == 0 || timeout < -1 || mtu < 23 || mtu > 517)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->connected)) return extra_error(call, ESP_ERR_INVALID_STATE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(client_request_t) + 6, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    client_request_t *request = (client_request_t *)job->data;
    request->flag = type == DGX_TCL_BLE_CLIENT_TYPE_RANDOM;
    request->argument = mtu;
    memcpy(request->data, bytes, 6);
    return submit(call, self, job, run_connect, timeout);
}

/* disconnect */

static esp_err_t disconnect_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    if (!atomic_load(&client->connected)) return ESP_OK;
    begin(client, OP_DISCONNECT);
    int rc = ble_gap_terminate(conn_of(client), BLE_ERR_REM_USER_CONN_TERM);
    if (rc) {
        finish(client, 0);
        await(client, job, INT64_MAX);
        return atomic_load(&client->connected) ? status_error(rc) : ESP_OK;
    }
    esp_err_t err = await(client, job, deadline_of(job->timeout));
    return atomic_load(&client->connected) ? (err == ESP_OK ? ESP_FAIL : err) : ESP_OK;
}

static esp_err_t run_disconnect(extra_io_job_t *job)
{
    return locked(job, disconnect_body);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_disconnect(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (timeout == 0 || timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    return submit(call, self, job, run_disconnect, timeout);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_connected(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->connected));
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_mtu(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self)
{
    uint16_t conn = conn_of(self);
    if (!atomic_load(&self->connected) || atomic_load(&self->busy) || conn == NO_CONNECTION)
        return extra_error(call, ESP_ERR_INVALID_STATE);
    return dgx_tcl_return_int(call, ble_att_mtu(conn));
}

static dgx_tcl_status_t append_properties(dgx_tcl_call_t *call, uint8_t properties)
{
    static const struct {uint8_t bit; const char *name;} names[] = {
        {BLE_GATT_CHR_PROP_BROADCAST, "broadcast"}, {BLE_GATT_CHR_PROP_READ, "read"},
        {BLE_GATT_CHR_PROP_WRITE_NO_RSP, "write_no_response"}, {BLE_GATT_CHR_PROP_WRITE, "write"},
        {BLE_GATT_CHR_PROP_NOTIFY, "notify"}, {BLE_GATT_CHR_PROP_INDICATE, "indicate"},
        {BLE_GATT_CHR_PROP_AUTH_SIGN_WRITE, "signed_write"}};
    char text[96];
    size_t used = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (properties & names[i].bit) used += snprintf(text + used, sizeof text - used, used ? " %s" : "%s", names[i].name);
    return dgx_tcl_append_str(call, text, used);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_characteristics(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self)
{
    if (!atomic_load(&self->connected) || atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    dgx_tcl_status_t status = dgx_tcl_return_str(call, "", 0);
    pthread_mutex_lock(&self->lock);
    for (size_t i = 0; status == DGX_TCL_OK && i < self->characteristic_count; ++i) {
        const remote_characteristic_t *c = &self->characteristics[i];
        if (append_uuid(call, &c->service) != DGX_TCL_OK || append_uuid(call, &c->uuid) != DGX_TCL_OK ||
            append_properties(call, c->properties) != DGX_TCL_OK) status = DGX_TCL_ERROR;
    }
    pthread_mutex_unlock(&self->lock);
    return status;
}

/* read, write, subscribe */

static const remote_characteristic_t *find(dgx_tcl_ble_client_t *client, const client_request_t *request)
{
    for (size_t i = 0; i < client->characteristic_count; ++i) {
        const remote_characteristic_t *c = &client->characteristics[i];
        if (!ble_uuid_cmp(&c->service.u, &request->service.u) && !ble_uuid_cmp(&c->uuid.u, &request->uuid.u)) return c;
    }
    return NULL;
}

#define VALUE_TOO_LONG (BLE_HS_ENOMEM + 1000)

static int read_part(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    /* Not zero: a read given up is not continued. */
    if (!client) return BLE_HS_EDONE;
    int result = 0;
    if (error->status == 0 && attr) {
        uint16_t size = OS_MBUF_PKTLEN(attr->om);
        if (client->received + size > client->max_value) {
            finish_locked(client, VALUE_TOO_LONG);
            result = BLE_HS_ENOMEM;
        } else {
            os_mbuf_copydata(attr->om, 0, size, client->value + client->received);
            client->received += size;
        }
    } else finish_locked(client, error->status == BLE_HS_EDONE ? 0 : error->status);
    pthread_mutex_unlock(&client->lock);
    return result;
}

static esp_err_t read_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    client_request_t *request = (client_request_t *)job->data;
    if (!atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    const remote_characteristic_t *c = find(client, request);
    if (!c) return ESP_ERR_NOT_FOUND;
    if (!(c->properties & BLE_GATT_CHR_PROP_READ)) return ESP_ERR_NOT_SUPPORTED;
    uint32_t sequence = begin(client, OP_GATT);
    gatt_started(client, ble_gattc_read_long(conn_of(client), c->value, 0, read_part, token(sequence)));
    esp_err_t err = await(client, job, deadline_of(job->timeout));
    pthread_mutex_lock(&client->lock);
    int status = client->status;
    size_t size = client->received;
    if (err == ESP_OK) memcpy(extra_io_output(job), client->value, size);
    pthread_mutex_unlock(&client->lock);
    if (status == VALUE_TOO_LONG) return ESP_ERR_INVALID_SIZE;
    if (err == ESP_OK) job->output_size = size;
    return err;
}

static esp_err_t run_read(extra_io_job_t *job)
{
    return locked(job, read_body);
}

static int written(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    dgx_tcl_ble_client_t *client = operation_of(arg);
    if (!client) return 0;
    finish_locked(client, error->status);
    pthread_mutex_unlock(&client->lock);
    return 0;
}

static esp_err_t write_handle(dgx_tcl_ble_client_t *client, extra_io_job_t *job, uint16_t handle, const uint8_t *data,
    size_t size, bool response)
{
    uint16_t conn = conn_of(client);
    uint16_t mtu = ble_att_mtu(conn);
    if (!response) {
        if (size > (size_t)(mtu - 3)) return ESP_ERR_INVALID_SIZE;
        return status_error(ble_gattc_write_no_rsp_flat(conn, handle, data, size));
    }
    uint32_t sequence = begin(client, OP_GATT);
    int rc;
    if (size <= (size_t)(mtu - 3)) rc = ble_gattc_write_flat(conn, handle, data, size, written, token(sequence));
    else {
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data, size);
        rc = om ? ble_gattc_write_long(conn, handle, 0, om, written, token(sequence)) : BLE_HS_ENOMEM;
    }
    gatt_started(client, rc);
    return await(client, job, deadline_of(job->timeout));
}

static esp_err_t write_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    client_request_t *request = (client_request_t *)job->data;
    if (!atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    const remote_characteristic_t *c = find(client, request);
    if (!c) return ESP_ERR_NOT_FOUND;
    uint8_t needed = request->flag ? BLE_GATT_CHR_PROP_WRITE : BLE_GATT_CHR_PROP_WRITE_NO_RSP;
    if (!(c->properties & needed)) return ESP_ERR_NOT_SUPPORTED;
    return write_handle(client, job, c->value, request->data, request->size, request->flag);
}

static esp_err_t run_write(extra_io_job_t *job)
{
    return locked(job, write_body);
}

static esp_err_t subscribe_body(dgx_tcl_ble_client_t *client, extra_io_job_t *job)
{
    client_request_t *request = (client_request_t *)job->data;
    if (!atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    const remote_characteristic_t *c = find(client, request);
    if (!c) return ESP_ERR_NOT_FOUND;
    uint8_t needed = request->argument == 2 ? BLE_GATT_CHR_PROP_INDICATE : request->argument == 1 ? BLE_GATT_CHR_PROP_NOTIFY : 0;
    if (!c->cccd || (needed && !(c->properties & needed))) return ESP_ERR_NOT_SUPPORTED;
    uint8_t value[2] = {(uint8_t)request->argument, 0};
    return write_handle(client, job, c->cccd, value, 2, true);
}

static esp_err_t run_subscribe(extra_io_job_t *job)
{
    return locked(job, subscribe_body);
}

static dgx_tcl_status_t characteristic_job(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *client, dgx_tcl_str_t service,
    dgx_tcl_str_t characteristic, dgx_tcl_bytes_t data, size_t output, int32_t timeout, extra_io_run_t run,
    int32_t argument, bool flag)
{
    ble_uuid_any_t service_uuid, uuid;
    if (!uuid_from_text(service, &service_uuid) || !uuid_from_text(characteristic, &uuid) || timeout == 0 || timeout < -1 ||
        data.len > 512) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!atomic_load(&client->connected)) return extra_error(call, ESP_ERR_INVALID_STATE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(client_request_t) + data.len, output);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    client_request_t *request = (client_request_t *)job->data;
    request->service = service_uuid;
    request->uuid = uuid;
    request->argument = argument;
    request->flag = flag;
    request->size = data.len;
    if (data.len) memcpy(request->data, data.data, data.len);
    return submit(call, client, job, run, timeout);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_read(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, dgx_tcl_str_t service,
    dgx_tcl_str_t characteristic, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    return characteristic_job(call, self, service, characteristic, (dgx_tcl_bytes_t){0}, self->max_value, timeout, run_read, 0,
        false);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_write(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, dgx_tcl_str_t service,
    dgx_tcl_str_t characteristic, dgx_tcl_bytes_t data, bool response, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    return characteristic_job(call, self, service, characteristic, data, 0, timeout, run_write, 0, response);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_subscribe(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, dgx_tcl_str_t service,
    dgx_tcl_str_t characteristic, bool indicate, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    return characteristic_job(call, self, service, characteristic, (dgx_tcl_bytes_t){0}, 0, timeout, run_subscribe,
        indicate ? 2 : 1, false);
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_unsubscribe(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, dgx_tcl_str_t service,
    dgx_tcl_str_t characteristic, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    return characteristic_job(call, self, service, characteristic, (dgx_tcl_bytes_t){0}, 0, timeout, run_subscribe, 0, false);
}

/* wait, lost */

static dgx_tcl_status_t event_result(dgx_tcl_call_t *call, const client_event_t *event)
{
    if (event->type == EVENT_DISCONNECTED)
        return dgx_tcl_append_str(call, DGX_TCL_LIT("type")) != DGX_TCL_OK ||
               dgx_tcl_append_str(call, DGX_TCL_LIT("disconnected")) != DGX_TCL_OK ||
               dgx_tcl_append_str(call, DGX_TCL_LIT("reason")) != DGX_TCL_OK ||
               dgx_tcl_append_int(call, event->reason) != DGX_TCL_OK ? DGX_TCL_ERROR : DGX_TCL_OK;
    return dgx_tcl_append_str(call, DGX_TCL_LIT("type")) != DGX_TCL_OK ||
           dgx_tcl_append_str(call, DGX_TCL_LIT("notification")) != DGX_TCL_OK ||
           dgx_tcl_append_str(call, DGX_TCL_LIT("service")) != DGX_TCL_OK || append_uuid(call, &event->service) != DGX_TCL_OK ||
           dgx_tcl_append_str(call, DGX_TCL_LIT("characteristic")) != DGX_TCL_OK || append_uuid(call, &event->uuid) != DGX_TCL_OK ||
           dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK ||
           dgx_tcl_append_bytes(call, event->bytes, event->size) != DGX_TCL_OK ||
           dgx_tcl_append_str(call, DGX_TCL_LIT("indication")) != DGX_TCL_OK ||
           dgx_tcl_append_int(call, event->indication) != DGX_TCL_OK ? DGX_TCL_ERROR : DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_wait(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("BLE wait requires a script that can wait"));
        if (timeout) {
            deadline = malloc(sizeof *deadline);
            if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
            *deadline = deadline_of(timeout);
            call->state = (uintptr_t)deadline;
        }
    }
    client_event_t *event;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (xQueueReceive(self->events, &event, 0) == pdTRUE) {
        status = event_result(call, event);
        free(event);
    } else if (deadline && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 10);
    free(deadline);
    call->state = 0;
    return status;
}

dgx_tcl_status_t dgx_tcl_ble_client_ble_client_lost(dgx_tcl_call_t *call, dgx_tcl_ble_client_t *self)
{
    return dgx_tcl_return_int(call, atomic_load(&self->lost));
}

dgx_tcl_status_t dgx_tcl_extra_ble_client_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_ble_client_commands, NULL);
}
