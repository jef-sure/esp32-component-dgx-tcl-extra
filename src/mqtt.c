#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "io.h"
#include "extra_mqtt_tcl.h"

typedef struct {
    esp_mqtt_event_id_t type;
    int id;
    int qos;
    int reason;
    int error_type;
    int tls_error;
    int socket_error;
    bool retain;
    bool dup;
    bool session_present;
    size_t topic_size;
    size_t body_size;
    size_t received;
    uint8_t bytes[];
} mqtt_event_t;

struct dgx_tcl_mqtt_client {
    extra_io_work_t cleanup;
    extra_io_worker_t *worker;
    esp_mqtt_client_handle_t handle;
    dgx_tcl_t *tcl;
    pthread_mutex_t lock;
    QueueHandle_t events;
    mqtt_event_t *partial;
    char *ca;
    size_t max_message;
    atomic_uint refs;
    atomic_uint lost;
    atomic_bool closing;
    atomic_bool busy;
    atomic_bool started;
    atomic_bool connected;
    atomic_int connect_error;
    bool notify;
};

static const char *event_name(esp_mqtt_event_id_t type)
{
    switch (type) {
    case MQTT_EVENT_CONNECTED: return "connected";
    case MQTT_EVENT_DISCONNECTED: return "disconnected";
    case MQTT_EVENT_SUBSCRIBED: return "subscribed";
    case MQTT_EVENT_UNSUBSCRIBED: return "unsubscribed";
    case MQTT_EVENT_PUBLISHED: return "published";
    case MQTT_EVENT_DATA: return "message";
    case MQTT_EVENT_ERROR: return "error";
    case MQTT_EVENT_DELETED: return "deleted";
    default: return NULL;
    }
}

/* The MQTT task copies complete events before the SDK releases their data.
 * The notification contains only the event name; wait returns the bytes. */
static void queue_event(dgx_tcl_mqtt_client_t *client, mqtt_event_t *event)
{
    const char *name = event_name(event->type);
    if (xQueueSend(client->events, &event, 0) != pdTRUE) {
        atomic_fetch_add(&client->lost, 1);
        free(event);
        return;
    }
    if (client->notify) dgx_tcl_method_post(client->tcl, client, "on_event", &name, NULL, 1);
}

static void drop_partial(dgx_tcl_mqtt_client_t *client)
{
    if (!client->partial) return;
    free(client->partial);
    client->partial = NULL;
    atomic_fetch_add(&client->lost, 1);
}

static void message_data(dgx_tcl_mqtt_client_t *client, esp_mqtt_event_handle_t source)
{
    if (!source->current_data_offset && source->topic) {
        drop_partial(client);
        if (source->topic_len <= 0 || source->total_data_len < 0 ||
            (size_t)source->topic_len > client->max_message ||
            (size_t)source->total_data_len > client->max_message - source->topic_len) {
            atomic_fetch_add(&client->lost, 1);
            return;
        }
        size_t size = (size_t)source->topic_len + source->total_data_len;
        mqtt_event_t *event = calloc(1, sizeof *event + size);
        if (!event) {
            atomic_fetch_add(&client->lost, 1);
            return;
        }
        event->type = MQTT_EVENT_DATA;
        event->id = source->msg_id;
        event->qos = source->qos;
        event->retain = source->retain;
        event->dup = source->dup;
        event->topic_size = source->topic_len;
        event->body_size = source->total_data_len;
        memcpy(event->bytes, source->topic, event->topic_size);
        client->partial = event;
    }
    mqtt_event_t *event = client->partial;
    if (!event) return;
    if (source->current_data_offset < 0 || source->data_len < 0 ||
        (size_t)source->current_data_offset != event->received ||
        (size_t)source->data_len > event->body_size - event->received) {
        drop_partial(client);
        return;
    }
    if (source->data_len) memcpy(event->bytes + event->topic_size + event->received, source->data, source->data_len);
    event->received += source->data_len;
    if (event->received == event->body_size) {
        client->partial = NULL;
        queue_event(client, event);
    }
}

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    dgx_tcl_mqtt_client_t *client = arg;
    esp_mqtt_event_handle_t source = data;
    pthread_mutex_lock(&client->lock);
    if (atomic_load(&client->closing) || !event_name(id)) {
        pthread_mutex_unlock(&client->lock);
        return;
    }
    if (id == MQTT_EVENT_CONNECTED) {
        atomic_store(&client->connected, true);
        atomic_store(&client->connect_error, ESP_OK);
    } else if (id == MQTT_EVENT_DISCONNECTED) {
        atomic_store(&client->connected, false);
        drop_partial(client);
    } else if (id == MQTT_EVENT_ERROR) {
        esp_err_t error = source->error_handle ? source->error_handle->esp_tls_last_esp_err : ESP_FAIL;
        atomic_store(&client->connect_error, error == ESP_OK ? ESP_FAIL : error);
    }
    if (id == MQTT_EVENT_DATA) {
        message_data(client, source);
        pthread_mutex_unlock(&client->lock);
        return;
    }
    mqtt_event_t *event = calloc(1, sizeof *event);
    if (event) {
        event->type = id;
        event->id = source->msg_id;
        if (id == MQTT_EVENT_CONNECTED) event->session_present = source->session_present;
        if (id == MQTT_EVENT_SUBSCRIBED) event->qos = source->data_len ? (uint8_t)source->data[0] : -1;
        if (id == MQTT_EVENT_ERROR && source->error_handle) {
            event->error_type = source->error_handle->error_type;
            event->reason = source->error_handle->connect_return_code;
            event->tls_error = source->error_handle->esp_tls_last_esp_err;
            event->socket_error = source->error_handle->esp_transport_sock_errno;
        }
        queue_event(client, event);
    } else atomic_fetch_add(&client->lost, 1);
    pthread_mutex_unlock(&client->lock);
}

static void destroy_client(extra_io_work_t *work)
{
    dgx_tcl_mqtt_client_t *client = (dgx_tcl_mqtt_client_t *)work;
    if (client->handle) {
        esp_err_t err = esp_mqtt_client_destroy(client->handle);
        if (err != ESP_OK) ESP_LOGE("tcl_mqtt", "destroy: %s", esp_err_to_name(err));
    }
    if (client->events) {
        mqtt_event_t *event;
        while (xQueueReceive(client->events, &event, 0) == pdTRUE) free(event);
        vQueueDelete(client->events);
    }
    free(client->partial);
    free(client->ca);
    pthread_mutex_destroy(&client->lock);
    if (client->worker) extra_io_release(client->worker);
    free(client);
}

static void release_client(dgx_tcl_mqtt_client_t *client)
{
    if (atomic_fetch_sub(&client->refs, 1) != 1) return;
    if (client->worker) extra_io_enqueue(client->worker, &client->cleanup);
    else destroy_client(&client->cleanup);
}

void dgx_tcl_mqtt_client_free(dgx_tcl_mqtt_client_t *client)
{
    pthread_mutex_lock(&client->lock);
    atomic_store(&client->closing, true);
    pthread_mutex_unlock(&client->lock);
    release_client(client);
}

static bool valid_text(dgx_tcl_str_t text)
{
    return !text.len || !memchr(text.text, '\0', text.len);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_new(dgx_tcl_call_t *call, dgx_tcl_str_t uri, dgx_tcl_str_t client_id,
    dgx_tcl_str_t username, dgx_tcl_str_t password, dgx_tcl_str_t ca, int32_t keepalive, bool reconnect,
    int32_t max_message, int32_t queue, bool notify)
{
    bool tls = uri.len > 8 && !strncmp(uri.text, "mqtts://", 8);
    if ((!tls && (uri.len <= 7 || strncmp(uri.text, "mqtt://", 7))) || !valid_text(uri) ||
        !valid_text(client_id) || !valid_text(username) || !valid_text(password) || !valid_text(ca) ||
        keepalive <= 0 || keepalive > UINT16_MAX || max_message <= 0 || queue <= 0 ||
        (size_t)queue > SIZE_MAX / sizeof(mqtt_event_t *) || (ca.len && !tls)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (notify && !call->tcl->config.ring) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT notifications need a Tcl message ring"));
#ifndef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (tls && !ca.len) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
    dgx_tcl_mqtt_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    if (pthread_mutex_init(&client->lock, NULL) != 0) {
        free(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    client->cleanup.run = destroy_client;
    client->tcl = call->tcl;
    client->max_message = max_message;
    client->notify = notify;
    atomic_init(&client->refs, 1);
    atomic_init(&client->lost, 0);
    atomic_init(&client->busy, false);
    atomic_init(&client->closing, false);
    atomic_init(&client->started, false);
    atomic_init(&client->connected, false);
    atomic_init(&client->connect_error, ESP_OK);
    client->events = xQueueCreate(queue, sizeof(mqtt_event_t *));
    client->ca = ca.len ? strndup(ca.text, ca.len) : NULL;
    client->worker = extra_io_acquire_network();
    esp_err_t err = ESP_ERR_NO_MEM;
    if (client->events && (!ca.len || client->ca) && client->worker) {
        esp_mqtt_client_config_t config = {
            .broker.address.uri = uri.text,
            .broker.verification.certificate = client->ca,
            .credentials.client_id = client_id.len ? client_id.text : NULL,
            .credentials.username = username.len ? username.text : NULL,
            .credentials.authentication.password = password.len ? password.text : NULL,
            .session.protocol_ver = MQTT_PROTOCOL_V_3_1_1,
            .session.keepalive = keepalive,
            .network.disable_auto_reconnect = !reconnect,
            .outbox.limit = (uint64_t)max_message * queue + 1024,
        };
#if CONFIG_IDF_TARGET_LINUX
        config.task.priority = EXTRA_LINUX_TASK_PRIORITY;
#endif
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
        if (tls && !client->ca) config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
#endif
        err = esp_netif_init();
        if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
            client->handle = esp_mqtt_client_init(&config);
            err = client->handle ? esp_mqtt_client_register_event(client->handle, MQTT_EVENT_ANY, mqtt_event, client) : ESP_FAIL;
        }
    }
    if (err != ESP_OK) {
        dgx_tcl_mqtt_client_free(client);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, client);
}

static void release_job(void *object)
{
    dgx_tcl_mqtt_client_t *client = object;
    atomic_store(&client->busy, false);
    release_client(client);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *client, extra_io_job_t *job)
{
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    if (atomic_exchange(&client->busy, true)) {
        free(job);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    atomic_fetch_add(&client->refs, 1);
    job->object = client;
    job->release = release_job;
    return extra_io_submit(call, client->worker, job);
}

static bool cancelled(extra_io_job_t *job)
{
    dgx_tcl_mqtt_client_t *client = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&client->closing);
}

static esp_err_t stop_client(dgx_tcl_mqtt_client_t *client)
{
    esp_err_t err = esp_mqtt_client_stop(client->handle);
    if (err == ESP_OK) {
        atomic_store(&client->started, false);
        pthread_mutex_lock(&client->lock);
        if (atomic_exchange(&client->connected, false) && !atomic_load(&client->closing)) {
            mqtt_event_t *event = calloc(1, sizeof *event);
            if (event) {
                event->type = MQTT_EVENT_DISCONNECTED;
                queue_event(client, event);
            } else atomic_fetch_add(&client->lost, 1);
        }
        drop_partial(client);
        pthread_mutex_unlock(&client->lock);
    }
    return err;
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    dgx_tcl_mqtt_client_t *client = job->object;
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    atomic_store(&client->connect_error, ESP_OK);
    esp_err_t err = esp_mqtt_client_start(client->handle);
    if (err != ESP_OK) return err;
    atomic_store(&client->started, true);
    int64_t deadline = esp_timer_get_time() + (int64_t)job->timeout * 1000;
    while (!cancelled(job) && esp_timer_get_time() < deadline) {
        if (atomic_load(&client->connected)) return ESP_OK;
        err = atomic_load(&client->connect_error);
        if (err != ESP_OK) break;
        vTaskDelay(pdMS_TO_TICKS(20) ? pdMS_TO_TICKS(20) : 1);
    }
    stop_client(client);
    return err != ESP_OK ? err : ESP_ERR_TIMEOUT;
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_connect(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (timeout <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->started) || atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT connect requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_connect;
    job->timeout = timeout;
    return submit(call, self, job);
}

static esp_err_t run_disconnect(extra_io_job_t *job)
{
    return cancelled(job) ? ESP_ERR_INVALID_STATE : stop_client(job->object);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_disconnect(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self)
{
    if (call->entry) return extra_io_resume(call);
    if (atomic_load(&self->busy) || !atomic_load(&self->started)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT disconnect requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_disconnect;
    return submit(call, self, job);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_connected(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->connected));
}

typedef struct {
    int qos;
    bool retain;
    size_t topic_size;
    size_t payload_size;
    char data[];
} mqtt_operation_t;

static esp_err_t packet_result(extra_io_job_t *job, int id)
{
    job->argument = id;
    return id >= 0 ? ESP_OK : id == -2 ? ESP_ERR_NO_MEM : ESP_FAIL;
}

static dgx_tcl_status_t return_packet_id(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    return dgx_tcl_return_int(call, job->argument);
}

static esp_err_t run_subscribe(extra_io_job_t *job)
{
    dgx_tcl_mqtt_client_t *client = job->object;
    mqtt_operation_t *op = (mqtt_operation_t *)job->data;
    if (cancelled(job) || !atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    return packet_result(job, esp_mqtt_client_subscribe(client->handle, op->data, op->qos));
}

static esp_err_t run_unsubscribe(extra_io_job_t *job)
{
    dgx_tcl_mqtt_client_t *client = job->object;
    mqtt_operation_t *op = (mqtt_operation_t *)job->data;
    if (cancelled(job) || !atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    return packet_result(job, esp_mqtt_client_unsubscribe(client->handle, op->data));
}

static esp_err_t run_publish(extra_io_job_t *job)
{
    dgx_tcl_mqtt_client_t *client = job->object;
    mqtt_operation_t *op = (mqtt_operation_t *)job->data;
    if (cancelled(job) || !atomic_load(&client->connected)) return ESP_ERR_INVALID_STATE;
    const char *payload = op->payload_size ? op->data + op->topic_size + 1 : NULL;
    return packet_result(job, esp_mqtt_client_publish(client->handle, op->data, payload, op->payload_size, op->qos, op->retain));
}

static dgx_tcl_status_t operate(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *client, dgx_tcl_str_t topic,
    dgx_tcl_bytes_t payload, int32_t qos, bool retain, extra_io_run_t run)
{
    if (!topic.len || topic.len > UINT16_MAX || !valid_text(topic) || qos < 0 || qos > 2 ||
        topic.len > client->max_message || payload.len > client->max_message - topic.len ||
        (run == run_publish && (memchr(topic.text, '#', topic.len) || memchr(topic.text, '+', topic.len))))
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!atomic_load(&client->connected) || atomic_load(&client->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT operation requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(mqtt_operation_t) + topic.len + 1 + payload.len, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    mqtt_operation_t *op = (mqtt_operation_t *)job->data;
    op->qos = qos;
    op->retain = retain;
    op->topic_size = topic.len;
    op->payload_size = payload.len;
    memcpy(op->data, topic.text, topic.len);
    if (payload.len) memcpy(op->data + topic.len + 1, payload.data, payload.len);
    job->run = run;
    job->result = return_packet_id;
    return submit(call, client, job);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_subscribe(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self, dgx_tcl_str_t topic, int32_t qos)
{
    if (call->entry) return extra_io_resume(call);
    return operate(call, self, topic, (dgx_tcl_bytes_t){0}, qos, false, run_subscribe);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_unsubscribe(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self, dgx_tcl_str_t topic)
{
    if (call->entry) return extra_io_resume(call);
    return operate(call, self, topic, (dgx_tcl_bytes_t){0}, 0, false, run_unsubscribe);
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_publish(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self, dgx_tcl_str_t topic,
    dgx_tcl_bytes_t payload, int32_t qos, bool retain)
{
    if (call->entry) return extra_io_resume(call);
    return operate(call, self, topic, payload, qos, retain, run_publish);
}

static dgx_tcl_status_t event_result(dgx_tcl_call_t *call, const mqtt_event_t *event)
{
    const char *name = event_name(event->type);
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("type")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, name, strlen(name)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("id")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, event->id) != DGX_TCL_OK) return DGX_TCL_ERROR;
    if (event->type == MQTT_EVENT_DATA) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("topic")) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, (const char *)event->bytes, event->topic_size) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("payload")) != DGX_TCL_OK ||
            dgx_tcl_append_bytes(call, event->bytes + event->topic_size, event->body_size) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("retain")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->retain) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("dup")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->dup) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    if (event->type == MQTT_EVENT_DATA || event->type == MQTT_EVENT_SUBSCRIBED) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("qos")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->qos) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    if (event->type == MQTT_EVENT_CONNECTED) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("session_present")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->session_present) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    if (event->type == MQTT_EVENT_ERROR) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("error_type")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->error_type) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("reason")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->reason) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("tls_error")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->tls_error) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("socket_error")) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, event->socket_error) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_wait(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT wait requires a script that can wait"));
        if (timeout) {
            deadline = malloc(sizeof *deadline);
            if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
            *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
            call->state = (uintptr_t)deadline;
        }
    }
    mqtt_event_t *event;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (xQueueReceive(self->events, &event, 0) == pdTRUE) {
        status = event_result(call, event);
        free(event);
    } else if (deadline && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 10);
    free(deadline);
    call->state = 0;
    return status;
}

dgx_tcl_status_t dgx_tcl_mqtt_mqtt_client_lost(dgx_tcl_call_t *call, dgx_tcl_mqtt_client_t *self)
{
    return dgx_tcl_return_int(call, atomic_load(&self->lost));
}

dgx_tcl_status_t dgx_tcl_extra_mqtt_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_mqtt_commands, NULL);
}
