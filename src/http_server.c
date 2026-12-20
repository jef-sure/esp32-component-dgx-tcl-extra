#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "extra_http_server_tcl.h"

typedef struct {
    atomic_uint refs;
    atomic_bool done;
    SemaphoreHandle_t ready;
    int32_t id;
    int method;
    char *uri;
    uint8_t *body;
    size_t body_size;
    bool delivered;
    bool answered;
    int32_t status;
    char *type;
    uint8_t *response;
    size_t response_size;
    esp_err_t error;
} request_t;

struct dgx_tcl_http_server {
    pthread_mutex_t lock;
    httpd_handle_t handle;
    request_t *pending;
    int32_t next_id;
    size_t max_body;
    TickType_t request_timeout;
    bool closing;
};

static void release_request(request_t *request)
{
    if (atomic_fetch_sub(&request->refs, 1) != 1) return;
    if (request->ready) vSemaphoreDelete(request->ready);
    free(request->uri);
    free(request->body);
    free(request->type);
    free(request->response);
    free(request);
}

static request_t *new_request(httpd_req_t *req)
{
    request_t *request = calloc(1, sizeof *request);
    if (!request) return NULL;
    atomic_init(&request->refs, 1);
    atomic_init(&request->done, false);
    request->ready = xSemaphoreCreateBinary();
    request->uri = strdup(req->uri);
    request->method = req->method;
    request->body_size = req->content_len;
    if (request->body_size) request->body = malloc(request->body_size);
    if (!request->ready || !request->uri || (request->body_size && !request->body)) {
        release_request(request);
        return NULL;
    }
    return request;
}

static const char *status_reason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "";
    }
}

static esp_err_t send_response(httpd_req_t *req, request_t *request)
{
    char status[40];
    if (snprintf(status, sizeof status, "%d %s", (int)request->status, status_reason(request->status)) < 0) return ESP_FAIL;
    esp_err_t err = httpd_resp_set_status(req, status);
    if (err == ESP_OK) err = httpd_resp_set_type(req, request->type);
    if (err == ESP_OK) err = httpd_resp_send(req, request->response ? (const char *)request->response : "", request->response_size);
    return err;
}

static bool server_closing(dgx_tcl_http_server_t *server)
{
    pthread_mutex_lock(&server->lock);
    bool closing = server->closing;
    pthread_mutex_unlock(&server->lock);
    return closing;
}

/* The HTTP task owns the IDF request from receipt to response. The Tcl owner
 * only reads a copied request and supplies a copied response. */
static esp_err_t handle_request(httpd_req_t *req)
{
    dgx_tcl_http_server_t *server = req->user_ctx;
    if (req->content_len > server->max_body) {
        httpd_resp_send_err(req, HTTPD_413_CONTENT_TOO_LARGE, NULL);
        return ESP_FAIL;
    }
    request_t *request = new_request(req);
    if (!request) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    size_t received = 0;
    while (received < request->body_size) {
        if (server_closing(server)) {
            release_request(request);
            return ESP_FAIL;
        }
        int n = httpd_req_recv(req, (char *)request->body + received, request->body_size - received);
        if (n <= 0) {
            release_request(request);
            if (n == HTTPD_SOCK_ERR_TIMEOUT) httpd_resp_send_408(req);
            return ESP_FAIL;
        }
        received += n;
    }
    pthread_mutex_lock(&server->lock);
    if (server->closing) {
        pthread_mutex_unlock(&server->lock);
        release_request(request);
        return ESP_FAIL;
    }
    server->next_id = server->next_id == INT32_MAX ? 1 : server->next_id + 1;
    request->id = server->next_id;
    server->pending = request;
    pthread_mutex_unlock(&server->lock);

    xSemaphoreTake(request->ready, server->request_timeout);
    pthread_mutex_lock(&server->lock);
    server->pending = NULL;
    bool answered = request->answered;
    bool closing = server->closing;
    pthread_mutex_unlock(&server->lock);
    esp_err_t err;
    if (answered) {
        err = send_response(req, request);
    } else {
        if (!closing) httpd_resp_send_408(req);
        err = ESP_FAIL;
    }
    request->error = err;
    atomic_store(&request->done, true);
    release_request(request);
    return err;
}

void dgx_tcl_http_server_free(dgx_tcl_http_server_t *server)
{
    pthread_mutex_lock(&server->lock);
    server->closing = true;
    if (server->pending) xSemaphoreGive(server->pending->ready);
    pthread_mutex_unlock(&server->lock);
    if (server->handle) {
        esp_err_t err = httpd_stop(server->handle);
        if (err != ESP_OK) {
            ESP_LOGE("tcl_http", "stop: %s", esp_err_to_name(err));
            return;
        }
    }
    pthread_mutex_destroy(&server->lock);
    free(server);
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_new(dgx_tcl_call_t *call, int32_t port, int32_t control_port,
    int32_t max_body, int32_t request_timeout)
{
    if (port <= 0 || port > UINT16_MAX || control_port <= 0 || control_port > UINT16_MAX ||
        max_body < 0 || request_timeout <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint64_t ticks = (uint64_t)request_timeout * configTICK_RATE_HZ / 1000;
    if (ticks >= portMAX_DELAY) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_http_server_t *server = calloc(1, sizeof *server);
    if (!server) return extra_error(call, ESP_ERR_NO_MEM);
    if (pthread_mutex_init(&server->lock, NULL) != 0) {
        free(server);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    server->max_body = max_body;
    server->request_timeout = ticks ? ticks : 1;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.ctrl_port = control_port;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = httpd_start(&server->handle, &config);
    if (err == ESP_OK) {
        const httpd_uri_t route = {.uri = "/*", .method = HTTP_ANY, .handler = handle_request, .user_ctx = server};
        err = httpd_register_uri_handler(server->handle, &route);
    }
    if (err != ESP_OK) {
        dgx_tcl_http_server_free(server);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, server);
}

static dgx_tcl_status_t request_result(dgx_tcl_call_t *call, const request_t *request)
{
    const char *method = http_method_str(request->method);
    const char *query = strchr(request->uri, '?');
    size_t path_len = query ? (size_t)(query - request->uri) : strlen(request->uri);
    query = query ? query + 1 : "";
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("id")) != DGX_TCL_OK ||
        dgx_tcl_append_int(call, request->id) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("method")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, method, strlen(method)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("path")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, request->uri, path_len) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("query")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, query, strlen(query)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("body")) != DGX_TCL_OK ||
        dgx_tcl_append_bytes(call, request->body, request->body_size) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_wait(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("HTTP wait requires a script that can wait"));
        if (timeout) {
            deadline = malloc(sizeof *deadline);
            if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
            *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
            call->state = (uintptr_t)deadline;
        }
    }
    pthread_mutex_lock(&self->lock);
    request_t *request = self->pending;
    bool available = request && !request->delivered;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (available) {
        status = request_result(call, request);
        if (status == DGX_TCL_OK) request->delivered = true;
    }
    pthread_mutex_unlock(&self->lock);
    if (!available && deadline && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 10);
    free(deadline);
    call->state = 0;
    return status;
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_respond(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self, int32_t id,
    int32_t status, dgx_tcl_str_t type, dgx_tcl_bytes_t body)
{
    request_t *request = (request_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (request) release_request(request);
        call->state = 0;
        return DGX_TCL_OK;
    }
    if (!call->entry) {
        if (status < 200 || status > 599 || !type.len || body.len > INT32_MAX ||
            memchr(type.text, '\0', type.len) || memchr(type.text, '\r', type.len) || memchr(type.text, '\n', type.len))
            return extra_error(call, ESP_ERR_INVALID_ARG);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("HTTP response requires a script that can wait"));
        pthread_mutex_lock(&self->lock);
        request = self->pending;
        if (!request || request->id != id || !request->delivered || request->answered) {
            pthread_mutex_unlock(&self->lock);
            return extra_error(call, ESP_ERR_INVALID_STATE);
        }
        char *type_copy = strndup(type.text, type.len);
        uint8_t *body_copy = body.len ? malloc(body.len) : NULL;
        if (!type_copy || (body.len && !body_copy)) {
            free(type_copy);
            free(body_copy);
            pthread_mutex_unlock(&self->lock);
            return extra_error(call, ESP_ERR_NO_MEM);
        }
        if (body.len) memcpy(body_copy, body.data, body.len);
        request->type = type_copy;
        request->response = body_copy;
        request->response_size = body.len;
        request->status = status;
        request->answered = true;
        atomic_fetch_add(&request->refs, 1);
        call->state = (uintptr_t)request;
        xSemaphoreGive(request->ready);
        pthread_mutex_unlock(&self->lock);
    }
    if (!atomic_load(&request->done)) return dgx_tcl_wait_ms(call, 1);
    esp_err_t err = request->error;
    release_request(request);
    call->state = 0;
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_http_server_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_http_server_commands, NULL);
}
