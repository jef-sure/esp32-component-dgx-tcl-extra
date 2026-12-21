#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_transport.h"
#include "esp_transport_tcp.h"
#include "esp_transport_ssl.h"
#include "http_parser.h"
#include "esp_tls_crypto.h"
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include "esp_crt_bundle.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "io.h"
#include "extra_websocket_client_tcl.h"

enum { WS_CONT = 0, WS_TEXT = 1, WS_BINARY = 2, WS_CLOSE = 8, WS_PING = 9, WS_PONG = 10 };
typedef struct {
    const char *event;
    int type;
    size_t size;
    uint8_t bytes[];
} ws_event_t;

struct dgx_tcl_websocket_client {
    char *host, *path, *ca;
    int port, timeout, max_message;
    bool secure;
    esp_transport_handle_t transport;
    QueueHandle_t events;
    pthread_mutex_t lock;
    extra_io_worker_t *worker;
    atomic_uint refs, lost;
    atomic_bool closing, connected, busy;
    uint8_t *partial;
    size_t partial_size;
    int partial_type;
};

static void push_event(dgx_tcl_websocket_client_t *client, const char *event, int type, const uint8_t *data, size_t size)
{
    ws_event_t *item = malloc(sizeof *item + size);
    if (item) {
        *item = (ws_event_t){.event = event, .type = type, .size = size};
        if (size) memcpy(item->bytes, data, size);
        if (xQueueSend(client->events, &item, 0) == pdTRUE) return;
        free(item);
    }
    atomic_fetch_add(&client->lost, 1);
}

static void close_transport(dgx_tcl_websocket_client_t *client)
{
    if (client->transport) {
        esp_transport_close(client->transport);
        esp_transport_destroy(client->transport);
        client->transport = NULL;
    }
    free(client->partial);
    client->partial = NULL;
    client->partial_size = 0;
    client->partial_type = 0;
    if (atomic_exchange(&client->connected, false)) push_event(client, "close", 0, NULL, 0);
}

static void release_client(dgx_tcl_websocket_client_t *client)
{
    if (atomic_fetch_sub(&client->refs, 1) != 1) return;
    close_transport(client);
    if (client->events) {
        ws_event_t *event;
        while (xQueueReceive(client->events, &event, 0) == pdTRUE) free(event);
        vQueueDelete(client->events);
    }
    if (client->worker) extra_io_release(client->worker);
    pthread_mutex_destroy(&client->lock);
    free(client->host);
    free(client->path);
    free(client->ca);
    free(client);
}

void dgx_tcl_websocket_client_free(dgx_tcl_websocket_client_t *client)
{
    atomic_store(&client->closing, true);
    release_client(client);
}

static int remaining(dgx_tcl_websocket_client_t *client, int64_t deadline)
{
    if (atomic_load(&client->closing)) return 0;
    int64_t ms = (deadline - esp_timer_get_time() + 999) / 1000;
    return ms > 0 ? (int)ms : 0;
}

static int64_t deadline_for(dgx_tcl_websocket_client_t *client)
{
    return esp_timer_get_time() + (int64_t)client->timeout * 1000;
}

static esp_err_t transfer(dgx_tcl_websocket_client_t *client, uint8_t *data, size_t size, int64_t deadline, bool write)
{
    while (size) {
        int timeout = remaining(client, deadline);
        if (!timeout) return ESP_ERR_TIMEOUT;
        int count = write ? esp_transport_write(client->transport, (char *)data, size, timeout) :
                            esp_transport_read(client->transport, (char *)data, size, timeout);
        if (count < 0) return ESP_FAIL;
        if (count == 0) return ESP_ERR_TIMEOUT;
        data += count;
        size -= count;
    }
    return ESP_OK;
}

static esp_err_t send_frame(dgx_tcl_websocket_client_t *client, int type, const uint8_t *data, size_t size)
{
    uint8_t header[14] = {0x80 | type};
    size_t length = 2;
    if (size <= 125) header[1] = 0x80 | size;
    else if (size <= UINT16_MAX) {
        header[1] = 0x80 | 126;
        header[2] = size >> 8; header[3] = size;
        length = 4;
    } else {
        header[1] = 0x80 | 127;
        for (int i = 0; i < 8; ++i) header[2 + i] = (uint64_t)size >> (56 - 8 * i);
        length = 10;
    }
    uint8_t *mask = header + length;
    esp_fill_random(mask, 4);
    int64_t deadline = deadline_for(client);
    esp_err_t err = transfer(client, header, length + 4, deadline, true);
    uint8_t block[512];
    for (size_t offset = 0; err == ESP_OK && offset < size;) {
        size_t count = size - offset;
        if (count > sizeof block) count = sizeof block;
        for (size_t i = 0; i < count; ++i) block[i] = data[offset + i] ^ mask[(offset + i) % 4];
        err = transfer(client, block, count, deadline, true);
        offset += count;
    }
    return err;
}

static bool header_token(char *value, const char *token)
{
    char *save;
    for (char *part = strtok_r(value, ",", &save); part; part = strtok_r(NULL, ",", &save)) {
        while (*part == ' ' || *part == '\t') ++part;
        size_t len = strlen(part);
        while (len && (part[len - 1] == ' ' || part[len - 1] == '\t')) part[--len] = 0;
        if (!strcasecmp(part, token)) return true;
    }
    return false;
}

static esp_err_t handshake(dgx_tcl_websocket_client_t *client)
{
    uint8_t nonce[16], sha[20];
    unsigned char key[25], accept[29];
    size_t count;
    esp_fill_random(nonce, sizeof nonce);
    if (esp_crypto_base64_encode(key, sizeof key, &count, nonce, sizeof nonce)) return ESP_FAIL;
    key[count] = 0;
    char magic[61];
    snprintf(magic, sizeof magic, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    if (esp_crypto_sha1((uint8_t *)magic, strlen(magic), sha) ||
        esp_crypto_base64_encode(accept, sizeof accept, &count, sha, sizeof sha)) return ESP_FAIL;
    accept[count] = 0;
    const char *format = "GET %s HTTP/1.1\r\nHost: %s%s%s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n";
    bool ipv6 = strchr(client->host, ':') != NULL;
    char *request = NULL;
    int length = asprintf(&request, format, client->path, ipv6 ? "[" : "", client->host, ipv6 ? "]" : "", client->port, key);
    if (length < 0) return ESP_ERR_NO_MEM;
    int64_t deadline = deadline_for(client);
    esp_err_t err = transfer(client, (uint8_t *)request, length, deadline, true);
    free(request);
    if (err != ESP_OK) return err;
    char *response = malloc(4097);
    if (!response) return ESP_ERR_NO_MEM;
    size_t used = 0;
    do {
        err = transfer(client, (uint8_t *)response + used, 1, deadline, false);
        if (err != ESP_OK) break;
        ++used;
        if (used >= 4 && !memcmp(response + used - 4, "\r\n\r\n", 4)) break;
    } while (used < 4096);
    response[used] = 0;
    if (err == ESP_OK) {
        bool upgrade = false, connection = false, accepted = false, unexpected = false;
        char *save, *line = strtok_r(response, "\r\n", &save);
        if (used == 4096 || !line || strncmp(line, "HTTP/1.1 101", 12) || (line[12] && line[12] != ' ')) err = ESP_ERR_INVALID_RESPONSE;
        while (err == ESP_OK && (line = strtok_r(NULL, "\r\n", &save))) {
            char *value = strchr(line, ':');
            if (!value) {err = ESP_ERR_INVALID_RESPONSE; break;}
            *value++ = 0;
            while (*value == ' ' || *value == '\t') ++value;
            size_t len = strlen(value);
            while (len && (value[len - 1] == ' ' || value[len - 1] == '\t')) value[--len] = 0;
            if (!strcasecmp(line, "Upgrade")) upgrade |= header_token(value, "websocket");
            else if (!strcasecmp(line, "Connection")) connection |= header_token(value, "Upgrade");
            else if (!strcasecmp(line, "Sec-WebSocket-Accept")) accepted = !strcmp(value, (char *)accept);
            else if (!strcasecmp(line, "Sec-WebSocket-Extensions") || !strcasecmp(line, "Sec-WebSocket-Protocol")) unexpected = true;
        }
        if (!upgrade || !connection || !accepted || unexpected) err = ESP_ERR_INVALID_RESPONSE;
    }
    free(response);
    return err;
}

static bool valid_utf8(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size;) {
        uint8_t first = data[i++];
        if (first < 0x80) continue;
        unsigned count;
        uint32_t cp, minimum;
        if (first >= 0xc2 && first <= 0xdf) {count = 1; cp = first & 0x1f; minimum = 0x80;}
        else if (first >= 0xe0 && first <= 0xef) {count = 2; cp = first & 0x0f; minimum = 0x800;}
        else if (first >= 0xf0 && first <= 0xf4) {count = 3; cp = first & 7; minimum = 0x10000;}
        else return false;
        if (count > size - i) return false;
        while (count--) {
            uint8_t next = data[i++];
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}

static esp_err_t read_frame(dgx_tcl_websocket_client_t *client)
{
    int64_t deadline = deadline_for(client);
    uint8_t header[8];
    esp_err_t err = transfer(client, header, 2, deadline, false);
    if (err != ESP_OK) return err;
    bool fin = header[0] & 0x80;
    int type = header[0] & 0xf;
    uint64_t size = header[1] & 0x7f;
    if ((header[0] & 0x70) || (header[1] & 0x80)) return ESP_ERR_INVALID_RESPONSE;
    if (size == 126 || size == 127) {
        size_t length = size == 126 ? 2 : 8;
        err = transfer(client, header, length, deadline, false);
        if (err != ESP_OK) return err;
        size = 0;
        for (size_t i = 0; i < length; ++i) size = (size << 8) | header[i];
        if (size < (length == 2 ? 126 : 65536)) return ESP_ERR_INVALID_RESPONSE;
    }
    if (type >= WS_CLOSE) {
        if (!fin || size > 125 || type > WS_PONG || (type == WS_CLOSE && size == 1)) return ESP_ERR_INVALID_RESPONSE;
        uint8_t payload[125];
        err = transfer(client, payload, size, deadline, false);
        if (err != ESP_OK) return err;
        if (type == WS_PING) return send_frame(client, WS_PONG, payload, size);
        if (type == WS_CLOSE) {
            if (size >= 2) {
                unsigned code = (payload[0] << 8) | payload[1];
                if (code < 1000 || code >= 5000 || code == 1004 || code == 1005 || code == 1006 ||
                    code == 1015 || (code >= 1016 && code < 3000) || !valid_utf8(payload + 2, size - 2)) return ESP_ERR_INVALID_RESPONSE;
            }
            send_frame(client, WS_CLOSE, payload, size);
            close_transport(client);
        }
        return ESP_OK;
    }
    if (type == WS_CONT ? !client->partial_type : (type > WS_BINARY || client->partial_type)) return ESP_ERR_INVALID_RESPONSE;
    if (size > (uint64_t)client->max_message - client->partial_size) return ESP_ERR_INVALID_SIZE;
    if (type) client->partial_type = type;
    if (size) {
        uint8_t *data = realloc(client->partial, client->partial_size + size);
        if (!data) return ESP_ERR_NO_MEM;
        client->partial = data;
        err = transfer(client, data + client->partial_size, size, deadline, false);
        if (err != ESP_OK) return err;
        client->partial_size += size;
    }
    if (fin) {
        if (client->partial_type == WS_TEXT && !valid_utf8(client->partial, client->partial_size)) return ESP_ERR_INVALID_RESPONSE;
        push_event(client, "message", client->partial_type, client->partial, client->partial_size);
        free(client->partial);
        client->partial = NULL;
        client->partial_size = 0;
        client->partial_type = 0;
    }
    return ESP_OK;
}

static void reader(void *arg)
{
    dgx_tcl_websocket_client_t *client = arg;
    while (!atomic_load(&client->closing)) {
        if (atomic_load(&client->connected)) {
            pthread_mutex_lock(&client->lock);
            if (client->transport) {
                int ready = esp_transport_poll_read(client->transport, 20);
                esp_err_t err = ready < 0 ? ESP_FAIL : ready ? read_frame(client) : ESP_OK;
                if (err != ESP_OK) {
                    if (err == ESP_ERR_INVALID_RESPONSE || err == ESP_ERR_INVALID_SIZE) {
                        uint8_t code[] = {0x03, err == ESP_ERR_INVALID_SIZE ? 0xf1 : 0xea};
                        send_frame(client, WS_CLOSE, code, sizeof code);
                    }
                    push_event(client, "error", err, NULL, 0);
                    close_transport(client);
                }
            }
            pthread_mutex_unlock(&client->lock);
        }
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
    release_client(client);
    vTaskDelete(NULL);
}

static bool valid_uri(dgx_tcl_str_t uri, struct http_parser_url *url, bool *secure)
{
    if (!uri.len || uri.len > 4096) return false;
    for (size_t i = 0; i < uri.len; ++i) if ((unsigned char)uri.text[i] <= 0x20 || uri.text[i] == 0x7f) return false;
    if (http_parser_parse_url(uri.text, uri.len, 0, url) || !(url->field_set & (1 << UF_HOST)) ||
        (url->field_set & ((1 << UF_FRAGMENT) | (1 << UF_USERINFO)))) return false;
    *secure = uri.len >= 6 && !memcmp(uri.text, "wss://", 6);
    return *secure || (uri.len >= 5 && !memcmp(uri.text, "ws://", 5));
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_new(dgx_tcl_call_t *call, dgx_tcl_str_t uri,
    dgx_tcl_str_t ca, int32_t max_message, int32_t queue, int32_t timeout)
{
    struct http_parser_url parsed = {0};
    bool secure;
    if (!valid_uri(uri, &parsed, &secure) || max_message <= 0 || (parsed.field_set & (1 << UF_PORT) && !parsed.port) || queue <= 0 || timeout <= 0 || ca.len > INT32_MAX ||
        (ca.len && memchr(ca.text, '\0', ca.len))) return extra_error(call, ESP_ERR_INVALID_ARG);
#ifndef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (secure && !ca.len) return extra_error(call, ESP_ERR_INVALID_ARG);
#endif
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return extra_error(call, err);
    dgx_tcl_websocket_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    if (pthread_mutex_init(&client->lock, NULL)) {free(client); return extra_error(call, ESP_ERR_NO_MEM);}
    atomic_init(&client->refs, 1);
    atomic_init(&client->lost, 0);
    atomic_init(&client->closing, false);
    atomic_init(&client->connected, false);
    atomic_init(&client->busy, false);
    client->secure = secure;
    client->port = parsed.field_set & (1 << UF_PORT) ? parsed.port : secure ? 443 : 80;
    client->timeout = timeout;
    client->max_message = max_message;
    client->host = strndup(uri.text + parsed.field_data[UF_HOST].off, parsed.field_data[UF_HOST].len);
    if (parsed.field_set & (1 << UF_PATH)) {
        size_t offset = parsed.field_data[UF_PATH].off;
        client->path = strndup(uri.text + offset, uri.len - offset);
    } else if (parsed.field_set & (1 << UF_QUERY)) {
        size_t offset = parsed.field_data[UF_QUERY].off - 1;
        if (asprintf(&client->path, "/%.*s", (int)(uri.len - offset), uri.text + offset) < 0) client->path = NULL;
    } else client->path = strdup("/");
    if (ca.len) client->ca = strndup(ca.text, ca.len);
    client->events = xQueueCreate(queue, sizeof(ws_event_t *));
    client->worker = extra_io_acquire_network();
    if (!client->host || !client->path || (ca.len && !client->ca) || !client->events || !client->worker) {
        release_client(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    atomic_fetch_add(&client->refs, 1);
    if (xTaskCreate(reader, "tcl_ws_rx", 4096, client, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        release_client(client);
        release_client(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    return dgx_tcl_return_instance(call, client);
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    dgx_tcl_websocket_client_t *client = job->object;
    pthread_mutex_lock(&client->lock);
    esp_err_t err = ESP_OK;
    if (atomic_load(&client->closing) || atomic_load(&job->cancelled) || client->transport) err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        client->transport = client->secure ? esp_transport_ssl_init() : esp_transport_tcp_init();
        if (!client->transport) err = ESP_ERR_NO_MEM;
        else if (client->secure) {
            if (client->ca) esp_transport_ssl_set_cert_data(client->transport, client->ca, strlen(client->ca));
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
            else esp_transport_ssl_crt_bundle_attach(client->transport, esp_crt_bundle_attach);
#endif
        }
        if (err == ESP_OK && esp_transport_connect(client->transport, client->host, client->port, client->timeout) != 0) err = ESP_FAIL;
        if (err == ESP_OK) err = handshake(client);
        if (atomic_load(&job->cancelled) || atomic_load(&client->closing)) err = ESP_ERR_INVALID_STATE;
        if (err == ESP_OK) {atomic_store(&client->connected, true); push_event(client, "open", 0, NULL, 0);}
        else close_transport(client);
    }
    pthread_mutex_unlock(&client->lock);
    return err;
}

static esp_err_t run_send(extra_io_job_t *job)
{
    dgx_tcl_websocket_client_t *client = job->object;
    pthread_mutex_lock(&client->lock);
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (client->transport && !atomic_load(&client->closing) && !atomic_load(&job->cancelled)) {
        err = send_frame(client, job->argument, job->data, job->input_size);
        if (err != ESP_OK) close_transport(client);
    }
    pthread_mutex_unlock(&client->lock);
    return err;
}

static esp_err_t run_disconnect(extra_io_job_t *job)
{
    dgx_tcl_websocket_client_t *client = job->object;
    pthread_mutex_lock(&client->lock);
    if (client->transport) send_frame(client, WS_CLOSE, NULL, 0);
    close_transport(client);
    pthread_mutex_unlock(&client->lock);
    return ESP_OK;
}

static void release_job(void *arg)
{
    dgx_tcl_websocket_client_t *client = arg;
    atomic_store(&client->busy, false);
    release_client(client);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *client, extra_io_run_t run,
    const uint8_t *data, size_t size, int type)
{
    if (atomic_load(&client->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("WebSocket operation requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(data, size, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run;
    job->object = client;
    job->release = release_job;
    job->argument = type;
    atomic_store(&client->busy, true);
    atomic_fetch_add(&client->refs, 1);
    return extra_io_submit(call, client->worker, job);
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_connect(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self)
{
    if (call->entry) return extra_io_resume(call);
    return submit(call, self, run_connect, NULL, 0, 0);
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_disconnect(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self)
{
    if (call->entry) return extra_io_resume(call);
    return submit(call, self, run_disconnect, NULL, 0, 0);
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_send(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self,
    dgx_tcl_value_t data, dgx_tcl_websocket_client_type_t type)
{
    if (call->entry) return extra_io_resume(call);
    const uint8_t *bytes;
    size_t size;
    if (type == DGX_TCL_WEBSOCKET_CLIENT_TYPE_TEXT) {
        dgx_tcl_str_t str;
        if (dgx_tcl_value_str(call, data, &str) != DGX_TCL_OK) return DGX_TCL_ERROR;
        bytes = (const uint8_t *)str.text; size = str.len;
    } else {
        dgx_tcl_bytes_t bin;
        if (dgx_tcl_value_bytes(call, data, &bin) != DGX_TCL_OK) return DGX_TCL_ERROR;
        bytes = bin.data; size = bin.len;
    }
    if (size > (size_t)self->max_message) return extra_error(call, ESP_ERR_INVALID_SIZE);
    if (type == DGX_TCL_WEBSOCKET_CLIENT_TYPE_TEXT && !valid_utf8(bytes, size)) return extra_error(call, ESP_ERR_INVALID_ARG);
    return submit(call, self, run_send, bytes, size, type == DGX_TCL_WEBSOCKET_CLIENT_TYPE_TEXT ? WS_TEXT : WS_BINARY);
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_connected(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->connected));
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_lost(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self)
{
    return dgx_tcl_return_int(call, atomic_load(&self->lost));
}

dgx_tcl_status_t dgx_tcl_websocket_client_websocket_client_wait(dgx_tcl_call_t *call, dgx_tcl_websocket_client_t *self, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {free((void *)call->state); call->state = 0; return DGX_TCL_OK;}
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("WebSocket wait requires a script that can wait"));
        int64_t *deadline = malloc(sizeof *deadline);
        if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
        *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
        call->state = (uintptr_t)deadline;
    }
    int64_t *deadline = (void *)call->state;
    ws_event_t *event;
    if (!self) {free(deadline); call->state = 0; return extra_error(call, ESP_ERR_INVALID_STATE);}
    if (xQueueReceive(self->events, &event, 0) != pdTRUE) {
        if (esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 1);
        free(deadline); call->state = 0;
        return DGX_TCL_OK;
    }
    free(deadline); call->state = 0;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("event")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, event->event, strlen(event->event)) != DGX_TCL_OK) status = DGX_TCL_ERROR;
    else if (!strcmp(event->event, "message")) {
        const char *type = event->type == WS_TEXT ? "text" : "binary";
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("type")) != DGX_TCL_OK || dgx_tcl_append_str(call, type, strlen(type)) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK) status = DGX_TCL_ERROR;
        else status = event->type == WS_TEXT ? dgx_tcl_append_str(call, (char *)event->bytes, event->size) : dgx_tcl_append_bytes(call, event->bytes, event->size);
    } else if (!strcmp(event->event, "error")) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("code")) != DGX_TCL_OK || dgx_tcl_append_int(call, event->type) != DGX_TCL_OK) status = DGX_TCL_ERROR;
    }
    free(event);
    return status;
}

dgx_tcl_status_t dgx_tcl_extra_websocket_client_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_websocket_client_commands, NULL);
}
