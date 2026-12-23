#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "io.h"
#include "extra_http_client_tcl.h"

struct dgx_tcl_http_client {
    extra_io_worker_t *worker;
    char *ca;
    int timeout;
    size_t max_body;
    size_t max_headers;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool closing;
};

typedef struct {
    esp_http_client_method_t method;
    size_t url_size;
    size_t body_size;
    size_t header_size;
    size_t response_size;
    size_t response_headers;
    size_t response_offset;
    int status;
    esp_err_t header_error;
    char data[];
} http_request_t;

static void release_client(dgx_tcl_http_client_t *client)
{
    if (atomic_fetch_sub(&client->refs, 1) != 1) return;
    if (client->worker) extra_io_release(client->worker);
    free(client->ca);
    free(client);
}

void dgx_tcl_http_client_free(dgx_tcl_http_client_t *client)
{
    atomic_store(&client->closing, true);
    release_client(client);
}

dgx_tcl_status_t dgx_tcl_http_client_http_client_new(dgx_tcl_call_t *call, int32_t timeout, int32_t max_body,
    int32_t max_headers, dgx_tcl_str_t ca)
{
    if (timeout <= 0 || max_body < 0 || max_headers <= 0 ||
        (ca.len && memchr(ca.text, '\0', ca.len))) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_http_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    /* Set up the network stack here, in the task of the interpreter: requests of
     * several clients run in different network tasks at once. */
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        free(client);
        return extra_error(call, err);
    }
    client->timeout = timeout;
    client->max_body = max_body;
    client->max_headers = max_headers;
    atomic_init(&client->refs, 1);
    atomic_init(&client->busy, false);
    atomic_init(&client->closing, false);
    client->ca = ca.len ? strndup(ca.text, ca.len) : NULL;
    client->worker = extra_io_acquire_network();
    if (!client->worker || (ca.len && !client->ca)) {
        release_client(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    return dgx_tcl_return_instance(call, client);
}

static bool cancelled(extra_io_job_t *job)
{
    dgx_tcl_http_client_t *client = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&client->closing);
}

static esp_err_t http_event(esp_http_client_event_t *event)
{
    extra_io_job_t *job = event->user_data;
    dgx_tcl_http_client_t *client = job->object;
    http_request_t *request = (http_request_t *)job->data;
    if (event->event_id != HTTP_EVENT_ON_HEADER || request->header_error != ESP_OK) return ESP_OK;
    size_t key_size = strlen(event->header_key);
    size_t value_size = strlen(event->header_value);
    size_t remaining = client->max_headers - request->response_headers;
    if (remaining < 4 || key_size > remaining - 4 || value_size > remaining - 4 - key_size) {
        request->header_error = ESP_ERR_INVALID_SIZE;
        return ESP_OK;
    }
    uint8_t *output = extra_io_output(job) + request->response_headers;
    memcpy(output, event->header_key, key_size);
    memcpy(output + key_size, ": ", 2);
    memcpy(output + key_size + 2, event->header_value, value_size);
    memcpy(output + key_size + 2 + value_size, "\r\n", 2);
    request->response_headers += key_size + value_size + 4;
    return ESP_OK;
}

static esp_err_t exchange(extra_io_job_t *job, esp_http_client_handle_t handle)
{
    dgx_tcl_http_client_t *client = job->object;
    http_request_t *request = (http_request_t *)job->data;
    const char *body = request->data + request->url_size + 1;
    const char *header = body + request->body_size;
    const char *end = header + request->header_size;
    while (header < end) {
        const char *value = header + strlen(header) + 1;
        esp_err_t err = esp_http_client_set_header(handle, header, value);
        if (err != ESP_OK) return err;
        header = value + strlen(value) + 1;
    }
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_http_client_open(handle, request->body_size);
    if (err != ESP_OK) return err;
    size_t sent = 0;
    while (sent < request->body_size) {
        if (cancelled(job)) return ESP_ERR_INVALID_STATE;
        size_t count = request->body_size - sent;
        if (count > 2048) count = 2048;
        int n = esp_http_client_write(handle, body + sent, count);
        if (n <= 0) return ESP_FAIL;
        sent += n;
    }
    int64_t length = esp_http_client_fetch_headers(handle);
    if (length < 0) return length == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_ERR_HTTP_FETCH_HEADER;
    if (request->header_error != ESP_OK) return request->header_error;
    request->status = esp_http_client_get_status_code(handle);
    if (request->status < 100 || request->status > 599) return ESP_ERR_INVALID_RESPONSE;
    if (request->method == HTTP_METHOD_HEAD || request->status == 204 || request->status == 304 ||
        (request->status >= 100 && request->status < 200)) return ESP_OK;
    if (length > (int64_t)client->max_body) return ESP_ERR_INVALID_SIZE;
    char *output = (char *)extra_io_output(job) + client->max_headers;
    for (;;) {
        if (cancelled(job)) return ESP_ERR_INVALID_STATE;
        size_t remaining = client->max_body - request->response_size;
        char excess;
        size_t count = remaining > 1024 ? 1024 : remaining;
        int n = esp_http_client_read(handle, count ? output + request->response_size : &excess, count ? count : 1);
        if (n < 0) return n == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_FAIL;
        if (request->header_error != ESP_OK) return request->header_error;
        if (!n) return esp_http_client_is_complete_data_received(handle) ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
        if (!count) return ESP_ERR_INVALID_SIZE;
        request->response_size += n;
    }
}

static esp_err_t run_request(extra_io_job_t *job)
{
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    dgx_tcl_http_client_t *client = job->object;
    http_request_t *request = (http_request_t *)job->data;
    bool tls = !strncmp(request->data, "https://", 8);
    esp_http_client_config_t config = {
        .url = request->data,
        .method = request->method,
        .timeout_ms = client->timeout,
        .disable_auto_redirect = true,
        .cert_pem = tls ? client->ca : NULL,
        .event_handler = http_event,
        .user_data = job,
        .buffer_size_tx = request->url_size + request->header_size + 256,
    };
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (tls && !client->ca) config.crt_bundle_attach = esp_crt_bundle_attach;
#endif
    esp_http_client_handle_t handle = esp_http_client_init(&config);
    if (!handle) return ESP_FAIL;
    esp_err_t err = exchange(job, handle);
    esp_http_client_cleanup(handle);
    return err;
}

static dgx_tcl_status_t response_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    http_request_t *request = (http_request_t *)job->data;
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("status")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, request->status) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("headers")) != DGX_TCL_OK ||
        dgx_tcl_append_bytes(call, extra_io_output(job), request->response_headers) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("body")) != DGX_TCL_OK ||
        dgx_tcl_append_bytes(call, extra_io_output(job) + request->response_offset, request->response_size) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

static void release_request(void *object)
{
    dgx_tcl_http_client_t *client = object;
    atomic_store(&client->busy, false);
    release_client(client);
}

static bool valid_header(dgx_tcl_str_t name, dgx_tcl_str_t value)
{
    if (!name.len || memchr(name.text, '\0', name.len) ||
        (value.len && (memchr(value.text, '\0', value.len) || memchr(value.text, '\r', value.len) || memchr(value.text, '\n', value.len)))) return false;
    for (size_t i = 0; i < name.len; ++i) {
        unsigned char c = name.text[i];
        if (c >= 'a' && c <= 'z') continue;
        if (c >= 'A' && c <= 'Z') continue;
        if (c >= '0' && c <= '9') continue;
        if (!strchr("!#$%&'*+-.^_`|~", c)) return false;
    }
    return strcasecmp(name.text, "Content-Length") && strcasecmp(name.text, "Transfer-Encoding");
}

static esp_http_client_method_t http_method(dgx_tcl_http_client_method_t method)
{
    switch (method) {
    case DGX_TCL_HTTP_CLIENT_METHOD_GET: return HTTP_METHOD_GET;
    case DGX_TCL_HTTP_CLIENT_METHOD_POST: return HTTP_METHOD_POST;
    case DGX_TCL_HTTP_CLIENT_METHOD_PUT: return HTTP_METHOD_PUT;
    case DGX_TCL_HTTP_CLIENT_METHOD_DELETE: return HTTP_METHOD_DELETE;
    case DGX_TCL_HTTP_CLIENT_METHOD_HEAD: return HTTP_METHOD_HEAD;
    case DGX_TCL_HTTP_CLIENT_METHOD_PATCH: return HTTP_METHOD_PATCH;
    case DGX_TCL_HTTP_CLIENT_METHOD_OPTIONS: return HTTP_METHOD_OPTIONS;
    }
    return HTTP_METHOD_GET;
}

dgx_tcl_status_t dgx_tcl_http_client_http_client_request(dgx_tcl_call_t *call, dgx_tcl_http_client_t *self,
    dgx_tcl_http_client_method_t method, dgx_tcl_str_t url, dgx_tcl_bytes_t body, dgx_tcl_list_t headers)
{
    if (call->entry) return extra_io_resume(call);
    bool tls = url.len > 8 && !strncmp(url.text, "https://", 8);
    if ((!tls && (url.len <= 7 || strncmp(url.text, "http://", 7))) || memchr(url.text, '\0', url.len) ||
        memchr(url.text, '\r', url.len) || memchr(url.text, '\n', url.len) || body.len > INT32_MAX ||
        (method == DGX_TCL_HTTP_CLIENT_METHOD_HEAD && body.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
#ifndef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (tls && !self->ca) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("HTTP request requires a script that can wait"));
    size_t count = dgx_tcl_list_count(headers);
    if (count % 2 || count > self->max_headers) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_str_t *texts = count ? calloc(count, sizeof *texts) : NULL;
    if (count && !texts) return extra_error(call, ESP_ERR_NO_MEM);
    size_t header_size = 0;
    for (size_t i = 0; i < count; i += 2) {
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(headers, i), &texts[i]) != DGX_TCL_OK ||
            dgx_tcl_value_str(call, dgx_tcl_list_item(headers, i + 1), &texts[i + 1]) != DGX_TCL_OK) {
            free(texts);
            return DGX_TCL_ERROR;
        }
        if (!valid_header(texts[i], texts[i + 1])) {
            free(texts);
            return extra_error(call, ESP_ERR_INVALID_ARG);
        }
        size_t remaining = self->max_headers - header_size;
        if (remaining < 2 || texts[i].len > remaining - 2 || texts[i + 1].len > remaining - 2 - texts[i].len) {
            free(texts);
            return extra_error(call, ESP_ERR_INVALID_SIZE);
        }
        header_size += texts[i].len + texts[i + 1].len + 2;
    }
    if (url.len > INT32_MAX - 256 || header_size > INT32_MAX - 256 - url.len ||
        body.len > SIZE_MAX - sizeof(http_request_t) - url.len - 1 - header_size) {
        free(texts);
        return extra_error(call, ESP_ERR_INVALID_SIZE);
    }
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(http_request_t) + url.len + 1 + body.len + header_size,
        self->max_headers + self->max_body);
    if (!job) {
        free(texts);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    http_request_t *request = (http_request_t *)job->data;
    request->method = http_method(method);
    request->url_size = url.len;
    request->body_size = body.len;
    request->header_size = header_size;
    request->response_offset = self->max_headers;
    memcpy(request->data, url.text, url.len);
    char *header = request->data + url.len + 1;
    if (body.len) memcpy(header, body.data, body.len);
    header += body.len;
    for (size_t i = 0; i < count; ++i) {
        if (texts[i].len) memcpy(header, texts[i].text, texts[i].len);
        header += texts[i].len + 1;
    }
    free(texts);
    atomic_store(&self->busy, true);
    atomic_fetch_add(&self->refs, 1);
    job->object = self;
    job->run = run_request;
    job->release = release_request;
    job->result = response_result;
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_extra_http_client_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_http_client_commands, NULL);
}
