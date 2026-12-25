#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#if CONFIG_IDF_TARGET_LINUX
#include "http_session_linux.h"
#endif
#include "io.h"
#include "utf8_priv.h"
#include "pack.h"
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
    const dgx_romfs_t *pack; /* the body is a file of this pack, not response */
    dgx_romfs_file_t file;
    esp_err_t error;
} request_t;

#ifdef CONFIG_HTTPD_WS_SUPPORT
typedef struct ws_session ws_session_t;
typedef struct ws_job ws_job_t;
typedef struct {
    int32_t client;
    const char *event;
    httpd_ws_type_t type;
    size_t size;
    uint8_t bytes[];
} ws_event_t;

struct ws_session {
    ws_session_t *next;
    dgx_tcl_http_server_t *server;
    int fd;
    int32_t id;
    bool receiving;
    httpd_ws_type_t type;
    uint8_t *partial;
    size_t size;
};

struct ws_job {
    ws_job_t *next;
    dgx_tcl_http_server_t *server;
    atomic_uint refs;
    atomic_bool done;
    int32_t client;
    esp_err_t error;
    httpd_ws_frame_t frame;
    uint8_t bytes[];
};
#endif

struct dgx_tcl_http_server {
    pthread_mutex_t lock;
    httpd_handle_t handle;
    request_t *pending;
    int32_t next_id;
    size_t max_body;
    TickType_t request_timeout;
    bool closing;
#ifdef CONFIG_HTTPD_WS_SUPPORT
    char *ws_path;
    QueueHandle_t ws_events;
    ws_session_t *ws_sessions;
    ws_job_t *ws_jobs;
    int32_t ws_next;
    atomic_uint ws_lost;
#endif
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

static bool bodiless(int status)
{
    return status == 204 || status == 304;
}

static esp_err_t send_all(httpd_req_t *req, const char *data, size_t size)
{
    while (size) {
        const int sent = httpd_send(req, data, size);
        if (sent <= 0) return ESP_ERR_HTTPD_RESP_SEND;
        data += sent;
        size -= sent;
    }
    return ESP_OK;
}

/* The head of an answer with the length of its body, alone: httpd_resp_send() sends the body with it. */
static esp_err_t send_head(httpd_req_t *req, const request_t *request, const char *status)
{
    char length[32] = "";
    if (!bodiless(request->status))
        snprintf(length, sizeof length, "Content-Length: %u\r\n", (unsigned)(request->pack ? request->file.size : request->response_size));
    static const char format[] = "HTTP/1.1 %s\r\nContent-Type: %s\r\n%s\r\n";
    const int len = snprintf(NULL, 0, format, status, request->type, length);
    char *head = len < 0 ? NULL : malloc(len + 1);
    if (!head) return ESP_ERR_NO_MEM;
    snprintf(head, len + 1, format, status, request->type, length);
    const esp_err_t err = send_all(req, head, len);
    free(head);
    return err;
}

/* A file of a pack that is not mapped, in pieces read as they go. A piece that cannot be read ends the connection, and
 * the client sees that the body is shorter than the head says. */
static esp_err_t send_pieces(httpd_req_t *req, const request_t *request, const char *status)
{
    enum { PIECE = 1024 };
    char *piece = malloc(PIECE);
    if (!piece) return ESP_ERR_NO_MEM;
    esp_err_t err = send_head(req, request, status);
    for (uint32_t at = 0; err == ESP_OK && at < request->file.size;) {
        const uint32_t n = request->file.size - at < PIECE ? request->file.size - at : PIECE;
        err = dgx_romfs_read(request->pack, &request->file, at, piece, n);
        if (err == ESP_OK) err = send_all(req, piece, n);
        at += n;
    }
    free(piece);
    return err;
}

static esp_err_t send_response(httpd_req_t *req, request_t *request)
{
    char status[40];
    if (snprintf(status, sizeof status, "%d %s", (int)request->status, status_reason(request->status)) < 0) return ESP_FAIL;
    if (request->method == HTTP_HEAD) return send_head(req, request, status);
    const char *body = request->response ? (const char *)request->response : "";
    size_t size = request->response_size;
    if (request->pack) {
        body = dgx_romfs_data(request->pack, &request->file);
        size = request->file.size;
        if (!body) return send_pieces(req, request, status);
    }
    esp_err_t err = httpd_resp_set_status(req, status);
    if (err == ESP_OK) err = httpd_resp_set_type(req, request->type);
    if (err == ESP_OK) err = httpd_resp_send(req, body, size);
    return err;
}

/* The type of a file by the end of its name. */
static const char *type_of(const char *path, size_t len)
{
    static const struct {
        const char *end, *type;
    } types[] = {
        {".html", "text/html"}, {".htm", "text/html"}, {".css", "text/css"}, {".js", "text/javascript"},
        {".json", "application/json"}, {".txt", "text/plain"}, {".svg", "image/svg+xml"}, {".png", "image/png"},
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".gif", "image/gif"}, {".ico", "image/x-icon"},
        {".wav", "audio/wav"}, {".gz", "application/gzip"},
    };
    for (size_t i = 0; i < sizeof types / sizeof types[0]; ++i) {
        const size_t n = strlen(types[i].end);
        if (len > n && !strncasecmp(path + len - n, types[i].end, n)) return types[i].type;
    }
    return "application/octet-stream";
}

static bool server_closing(dgx_tcl_http_server_t *server)
{
    pthread_mutex_lock(&server->lock);
    bool closing = server->closing;
    pthread_mutex_unlock(&server->lock);
    return closing;
}

#ifdef CONFIG_HTTPD_WS_SUPPORT
static void ws_push(dgx_tcl_http_server_t *server, int32_t client, const char *event,
    httpd_ws_type_t type, const uint8_t *data, size_t size)
{
    if (server->closing) return;
    ws_event_t *item = malloc(sizeof *item + size);
    if (item) {
        *item = (ws_event_t){.client = client, .event = event, .type = type, .size = size};
        if (size) memcpy(item->bytes, data, size);
        if (xQueueSend(server->ws_events, &item, 0) == pdTRUE) return;
        free(item);
    }
    atomic_fetch_add(&server->ws_lost, 1);
}

static void ws_close(void *arg)
{
    ws_session_t *session = arg;
    dgx_tcl_http_server_t *server = session->server;
    pthread_mutex_lock(&server->lock);
    ws_session_t **link = &server->ws_sessions;
    while (*link && *link != session) link = &(*link)->next;
    if (*link) *link = session->next;
    ws_push(server, session->id, "close", HTTPD_WS_TYPE_CLOSE, NULL, 0);
    pthread_mutex_unlock(&server->lock);
    free(session->partial);
    free(session);
}

static ws_session_t *ws_find(dgx_tcl_http_server_t *server, int32_t id)
{
    for (ws_session_t *session = server->ws_sessions; session; session = session->next)
        if (session->id == id) return session;
    return NULL;
}

/* Opens the session of a connection whose handshake has just completed. */
static esp_err_t ws_open(httpd_req_t *req)
{
    dgx_tcl_http_server_t *server = req->user_ctx;
    ws_session_t *session = calloc(1, sizeof *session);
    if (!session) return ESP_ERR_NO_MEM;
    session->server = server;
    session->fd = httpd_req_to_sockfd(req);
    pthread_mutex_lock(&server->lock);
    do {server->ws_next = server->ws_next == INT32_MAX ? 1 : server->ws_next + 1;}
    while (ws_find(server, server->ws_next));
    session->id = server->ws_next;
    session->next = server->ws_sessions;
    server->ws_sessions = session;
    req->sess_ctx = session;
    req->free_ctx = ws_close;
    ws_push(server, session->id, "open", HTTPD_WS_TYPE_CONTINUE, NULL, 0);
    pthread_mutex_unlock(&server->lock);
    return ESP_OK;
}

static esp_err_t handle_websocket(httpd_req_t *req)
{
    dgx_tcl_http_server_t *server = req->user_ctx;
    if (req->method == HTTP_GET) {
        /* The server calls this handler for a plain GET of the path too,
         * without a handshake; answer it instead of opening a session. */
        if (httpd_ws_get_fd_info(req->handle, httpd_req_to_sockfd(req)) != HTTPD_WS_CLIENT_WEBSOCKET)
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "WebSocket upgrade required");
#if CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT
        /* The post-handshake callback has opened the session. */
        return ESP_OK;
#else
        /* ESP-IDF 5 calls this handler right after the handshake. */
        return ws_open(req);
#endif
    }
    ws_session_t *session = req->sess_ctx;
    if (!session) return ESP_FAIL;
    httpd_ws_frame_t frame = {0};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) return err;
    if (frame.type == HTTPD_WS_TYPE_PING || frame.type == HTTPD_WS_TYPE_PONG || frame.type == HTTPD_WS_TYPE_CLOSE) {
        /* The handler takes control frames itself: ESP-IDF 5 leaves the
         * bytes of a PONG in the socket, and ESP-IDF 6 passes PONG to the
         * handler. Control frames may arrive between message fragments. */
        /* RFC 6455: a control frame is never fragmented and carries at most 125 bytes. */
        if (frame.len > 125 || !frame.final) return ESP_ERR_INVALID_SIZE;
        uint8_t payload[125];
        frame.payload = payload;
        if (frame.len && (err = httpd_ws_recv_frame(req, &frame, frame.len)) != ESP_OK) return err;
        if (frame.type == HTTPD_WS_TYPE_PONG) return ESP_OK;
        /* Answer PING with its data and CLOSE with an empty CLOSE; the
         * server closes the socket after a CLOSE frame. */
        httpd_ws_frame_t reply = {.final = true, .type = frame.type == HTTPD_WS_TYPE_PING ? HTTPD_WS_TYPE_PONG : HTTPD_WS_TYPE_CLOSE,
            .payload = frame.type == HTTPD_WS_TYPE_PING ? payload : NULL, .len = frame.type == HTTPD_WS_TYPE_PING ? frame.len : 0};
        return httpd_ws_send_frame(req, &reply);
    }
    if (frame.type == HTTPD_WS_TYPE_CONTINUE) {
        if (!session->receiving) return ESP_ERR_INVALID_STATE;
    } else {
        if (session->receiving || (frame.type != HTTPD_WS_TYPE_TEXT && frame.type != HTTPD_WS_TYPE_BINARY)) return ESP_ERR_INVALID_STATE;
        session->type = frame.type;
    }
    if (frame.len > server->max_body - session->size) return ESP_ERR_INVALID_SIZE;
    if (frame.len) {
        uint8_t *data = realloc(session->partial, session->size + frame.len);
        if (!data) return ESP_ERR_NO_MEM;
        session->partial = data;
        frame.payload = data + session->size;
        err = httpd_ws_recv_frame(req, &frame, frame.len);
        if (err != ESP_OK) return err;
        session->size += frame.len;
    }
    session->receiving = !frame.final;
    if (frame.final) {
        /* RFC 6455 requires closing a connection that sends invalid text. */
        if (session->type == HTTPD_WS_TYPE_TEXT && !extra_valid_utf8(session->partial, session->size)) return ESP_ERR_INVALID_ARG;
        pthread_mutex_lock(&server->lock);
        ws_push(server, session->id, "message", session->type, session->partial, session->size);
        pthread_mutex_unlock(&server->lock);
        free(session->partial);
        session->partial = NULL;
        session->size = 0;
    }
    return ESP_OK;
}

static void ws_release(ws_job_t *job)
{
    if (atomic_fetch_sub(&job->refs, 1) == 1) free(job);
}

/* Takes a message back; false when the task of the server has it already. */
static bool ws_unlink(dgx_tcl_http_server_t *server, ws_job_t *job)
{
    ws_job_t **link = &server->ws_jobs;
    while (*link && *link != job) link = &(*link)->next;
    if (!*link) return false;
    *link = job->next;
    return true;
}

/* Sends the queued messages, oldest first, in the task of the server. */
static void ws_send_queued(void *arg)
{
    dgx_tcl_http_server_t *server = arg;
    for (;;) {
        pthread_mutex_lock(&server->lock);
        ws_job_t *job = server->ws_jobs;
        if (job) server->ws_jobs = job->next;
        ws_session_t *session = job ? ws_find(server, job->client) : NULL;
        int fd = session && !server->closing ? session->fd : -1;
        pthread_mutex_unlock(&server->lock);
        if (!job) return;
        job->error = fd < 0 || httpd_ws_get_fd_info(server->handle, fd) != HTTPD_WS_CLIENT_WEBSOCKET ?
            ESP_ERR_INVALID_STATE : httpd_ws_send_frame_async(server->handle, fd, &job->frame);
        atomic_store(&job->done, true);
        ws_release(job);
    }
}
#endif

/* Waits until the script answers, the time is over or the server closes. This task also sends the messages of ws_send,
 * so it sends them here: the script that waits for its message to go may be the one that is to answer. */
static bool wait_answer(dgx_tcl_http_server_t *server, request_t *request, bool *closing)
{
    TimeOut_t start;
    TickType_t left = server->request_timeout;
    vTaskSetTimeOutState(&start);
    for (;;) {
#ifdef CONFIG_HTTPD_WS_SUPPORT
        ws_send_queued(server);
#endif
        const bool over = xTaskCheckForTimeOut(&start, &left) == pdTRUE;
        pthread_mutex_lock(&server->lock);
        const bool answered = request->answered;
        *closing = server->closing;
        bool queued = false;
#ifdef CONFIG_HTTPD_WS_SUPPORT
        queued = server->ws_jobs != NULL;
#endif
        /* a message queued while the request is pending has nobody else to send it */
        const bool end = !queued && (answered || *closing || over);
        if (end) server->pending = NULL;
        pthread_mutex_unlock(&server->lock);
        if (end) return answered;
        if (!queued) xSemaphoreTake(request->ready, left);
    }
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

    bool closing;
    const bool answered = wait_answer(server, request, &closing);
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
#ifdef CONFIG_HTTPD_WS_SUPPORT
    while (server->ws_jobs) {
        ws_job_t *job = server->ws_jobs;
        server->ws_jobs = job->next;
        job->error = ESP_ERR_INVALID_STATE;
        atomic_store(&job->done, true);
        ws_release(job);
    }
    if (server->ws_events) {
        ws_event_t *event;
        while (xQueueReceive(server->ws_events, &event, 0) == pdTRUE) free(event);
        vQueueDelete(server->ws_events);
    }
    free(server->ws_path);
#endif
    pthread_mutex_destroy(&server->lock);
    free(server);
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_new(dgx_tcl_call_t *call, int32_t port, int32_t control_port,
    int32_t max_body, int32_t request_timeout, dgx_tcl_str_t ws_path, int32_t ws_queue)
{
    if (port <= 0 || port > UINT16_MAX || control_port <= 0 || control_port > UINT16_MAX ||
        max_body < 0 || request_timeout <= 0 || ws_queue <= 0 ||
        (ws_path.len && (ws_path.text[0] != '/' || memchr(ws_path.text, '\0', ws_path.len) ||
            memchr(ws_path.text, '*', ws_path.len) || memchr(ws_path.text, '?', ws_path.len)))) return extra_error(call, ESP_ERR_INVALID_ARG);
#if !defined(CONFIG_HTTPD_WS_SUPPORT) || (ESP_IDF_VERSION_MAJOR >= 6 && !defined(CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT))
    /* ESP-IDF 6 opens a session only through the post-handshake callback,
     * which the option DGX_TCL_EXTRA_HTTP_WS turns on with WebSocket. */
    if (ws_path.len) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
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
#ifdef CONFIG_HTTPD_WS_SUPPORT
    atomic_init(&server->ws_lost, 0);
    if (ws_path.len) {
        server->ws_path = strndup(ws_path.text, ws_path.len);
        server->ws_events = xQueueCreate(ws_queue, sizeof(ws_event_t *));
        if (!server->ws_path || !server->ws_events) {
            dgx_tcl_http_server_free(server);
            return extra_error(call, ESP_ERR_NO_MEM);
        }
    }
#endif
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = port;
    config.ctrl_port = control_port;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
#if CONFIG_IDF_TARGET_LINUX
    config.task_priority = EXTRA_LINUX_TASK_PRIORITY;
    config.open_fn = host_http_session;
#endif
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = httpd_start(&server->handle, &config);
#ifdef CONFIG_HTTPD_WS_SUPPORT
    if (err == ESP_OK && server->ws_path) {
        const httpd_uri_t route = {.uri = server->ws_path, .method = HTTP_GET, .handler = handle_websocket,
            .user_ctx = server, .is_websocket = true, .handle_ws_control_frames = true,
#if CONFIG_HTTPD_WS_POST_HANDSHAKE_CB_SUPPORT
            /* ESP-IDF 6 does not call the handler for the handshake. */
            .ws_post_handshake_cb = ws_open,
#endif
        };
        err = httpd_register_uri_handler(server->handle, &route);
    }
#endif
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
    int32_t status, dgx_tcl_str_t type, dgx_tcl_bytes_t body, dgx_tcl_value_t pack_value, dgx_tcl_str_t file)
{
    request_t *request = (request_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (request) release_request(request);
        call->state = 0;
        return DGX_TCL_OK;
    }
    if (!call->entry) {
        if (status < 200 || status > 599 || body.len > INT32_MAX || (file.len && (body.len || bodiless(status))) ||
            memchr(type.text, '\0', type.len) || memchr(type.text, '\r', type.len) || memchr(type.text, '\n', type.len))
            return extra_error(call, ESP_ERR_INVALID_ARG);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("HTTP response requires a script that can wait"));
        /* the body a file of a pack, found before the request is taken: a wrong path is the script's error */
        const dgx_romfs_t *pack = NULL;
        dgx_romfs_file_t found = {0};
        dgx_tcl_str_t pack_name;
        if (dgx_tcl_value_str(call, pack_value, &pack_name) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (!file.len && pack_name.len) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (file.len) {
            if (extra_pack_of(call, pack_value, &pack) != DGX_TCL_OK) return DGX_TCL_ERROR;
            esp_err_t err = dgx_romfs_find(pack, file.text, &found);
            if (err == ESP_OK && found.is_dir) err = ESP_ERR_INVALID_ARG;
            if (err != ESP_OK) return extra_error(call, err);
        }
        if (!type.len) {
            const char *named = file.len ? type_of(file.text, file.len) : "text/plain";
            type.text = named;
            type.len = strlen(named);
        }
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
        request->pack = pack;
        request->file = found;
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

dgx_tcl_status_t dgx_tcl_http_server_http_server_ws_wait(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self, int32_t timeout)
{
#ifdef CONFIG_HTTPD_WS_SUPPORT
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!self->ws_events) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("WebSocket wait requires a script that can wait"));
        if (timeout) {
            deadline = malloc(sizeof *deadline);
            if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
            *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
            call->state = (uintptr_t)deadline;
        }
    }
    ws_event_t *event;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (xQueueReceive(self->ws_events, &event, 0) == pdTRUE) {
        if (dgx_tcl_append_str(call, DGX_TCL_LIT("event")) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, event->event, strlen(event->event)) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, DGX_TCL_LIT("client")) != DGX_TCL_OK || dgx_tcl_append_int(call, event->client) != DGX_TCL_OK) status = DGX_TCL_ERROR;
        if (status == DGX_TCL_OK && !strcmp(event->event, "message")) {
            const char *type = event->type == HTTPD_WS_TYPE_TEXT ? "text" : "binary";
            if (dgx_tcl_append_str(call, DGX_TCL_LIT("type")) != DGX_TCL_OK || dgx_tcl_append_str(call, type, strlen(type)) != DGX_TCL_OK ||
                dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK) status = DGX_TCL_ERROR;
            else if (event->type == HTTPD_WS_TYPE_TEXT) status = dgx_tcl_append_str(call, (const char *)event->bytes, event->size);
            else status = dgx_tcl_append_bytes(call, event->bytes, event->size);
        }
        free(event);
    } else if (deadline && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 10);
    free(deadline);
    call->state = 0;
    return status;
#else
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_ws_send(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self,
    int32_t client, dgx_tcl_value_t data, dgx_tcl_http_server_type_t type)
{
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ws_job_t *job = (ws_job_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (job) ws_release(job);
        call->state = 0;
        return DGX_TCL_OK;
    }
    if (!call->entry) {
        if (!self->ws_events) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("WebSocket send requires a script that can wait"));
        const uint8_t *bytes;
        size_t size;
        if (type == DGX_TCL_HTTP_SERVER_TYPE_TEXT) {
            dgx_tcl_str_t text;
            if (dgx_tcl_value_str(call, data, &text) != DGX_TCL_OK) return DGX_TCL_ERROR;
            bytes = (const uint8_t *)text.text; size = text.len;
        } else {
            dgx_tcl_bytes_t binary;
            if (dgx_tcl_value_bytes(call, data, &binary) != DGX_TCL_OK) return DGX_TCL_ERROR;
            bytes = binary.data; size = binary.len;
        }
        if (size > self->max_body) return extra_error(call, ESP_ERR_INVALID_SIZE);
        job = calloc(1, sizeof *job + size);
        if (!job) return extra_error(call, ESP_ERR_NO_MEM);
        job->server = self;
        job->client = client;
        job->frame.type = type == DGX_TCL_HTTP_SERVER_TYPE_TEXT ? HTTPD_WS_TYPE_TEXT : HTTPD_WS_TYPE_BINARY;
        job->frame.payload = job->bytes;
        job->frame.len = size;
        if (size) memcpy(job->bytes, bytes, size);
        atomic_init(&job->refs, 2);
        atomic_init(&job->done, false);
        pthread_mutex_lock(&self->lock);
        if (!ws_find(self, client) || self->closing) {
            pthread_mutex_unlock(&self->lock);
            free(job);
            return extra_error(call, ESP_ERR_INVALID_STATE);
        }
        ws_job_t **last = &self->ws_jobs;
        while (*last) last = &(*last)->next;
        *last = job;
        /* The task of the server is in wait_answer() while a request is pending: wake it there. */
        const bool pending = self->pending != NULL;
        if (pending) xSemaphoreGive(self->pending->ready);
        pthread_mutex_unlock(&self->lock);
        esp_err_t err = pending ? ESP_OK : httpd_queue_work(self->handle, ws_send_queued, self);
        if (err != ESP_OK) {
            pthread_mutex_lock(&self->lock);
            const bool mine = ws_unlink(self, job);
            pthread_mutex_unlock(&self->lock);
            if (mine) {
                free(job);
                return extra_error(call, err);
            }
        }
        call->state = (uintptr_t)job;
    }
    if (!atomic_load(&job->done)) return dgx_tcl_wait_ms(call, 1);
    esp_err_t err = job->error;
    ws_release(job);
    call->state = 0;
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
#else
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_ws_clients(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self)
{
#ifdef CONFIG_HTTPD_WS_SUPPORT
    dgx_tcl_status_t status = DGX_TCL_OK;
    pthread_mutex_lock(&self->lock);
    for (ws_session_t *session = self->ws_sessions; session && status == DGX_TCL_OK; session = session->next)
        status = dgx_tcl_append_int(call, session->id);
    pthread_mutex_unlock(&self->lock);
    return status;
#else
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
}

dgx_tcl_status_t dgx_tcl_http_server_http_server_ws_lost(dgx_tcl_call_t *call, dgx_tcl_http_server_t *self)
{
#ifdef CONFIG_HTTPD_WS_SUPPORT
    return dgx_tcl_return_int(call, atomic_load(&self->ws_lost));
#else
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
}

dgx_tcl_status_t dgx_tcl_extra_http_server_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_http_server_commands, NULL);
}
