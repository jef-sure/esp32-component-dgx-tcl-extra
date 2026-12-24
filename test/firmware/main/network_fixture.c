#include <stdatomic.h>
#include <string.h>
#include <strings.h>

#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "network_fixture_tcl.h"
#include "uninterrupted.h"

enum { IDLE, RUNNING, DONE };

/* A test peer on the loopback interface. Its task never calls Tcl. */
static struct {
    atomic_int state;
    int port;
    int socket;
    int32_t delay;
    int32_t seconds;
    size_t input_size;
    size_t output_size;
    esp_err_t error;
    uint8_t input[1024];
    uint8_t output[4096];
} peer;

static dgx_tcl_status_t test_error(dgx_tcl_call_t *call, esp_err_t err)
{
    return dgx_tcl_error_code(call, NULL, "ESP_ERR", esp_err_to_name(err), err);
}

static struct sockaddr_in local_address(int port)
{
    return (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
}

static bool socket_timeout(int fd, int seconds)
{
    const struct timeval timeout = {.tv_sec = seconds};
    return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == 0;
}

/* A persistent HTTP connection may stay open after its response. The test
 * peer reads the complete Content-Length body without waiting for EOF. */
static bool complete_http_message(bool request)
{
    const uint8_t *start = peer.output;
    const uint8_t *end = start + peer.output_size;
    const uint8_t *body = NULL;
    for (const uint8_t *p = start; end - p >= 4; ++p) {
        if (memcmp(p, "\r\n\r\n", 4) == 0) {
            body = p + 4;
            break;
        }
    }
    if (!body) return false;
    const char name[] = "Content-Length:";
    for (const uint8_t *line = start; line < body;) {
        const uint8_t *next = memchr(line, '\n', body - line);
        if (!next) break;
        if (next - line >= sizeof name - 1 && strncasecmp((const char *)line, name, sizeof name - 1) == 0) {
            const uint8_t *p = line + sizeof name - 1;
            while (p < next && (*p == ' ' || *p == '\t')) ++p;
            size_t length = 0;
            if (p == next || *p < '0' || *p > '9') return false;
            while (p < next && *p >= '0' && *p <= '9') {
                length = length * 10 + *p++ - '0';
                if (length > sizeof peer.output) return false;
            }
            return (size_t)(end - body) >= length;
        }
        line = next + 1;
    }
    return request;
}

static esp_err_t exchange_http(int fd)
{
    struct sockaddr_in address = local_address(peer.port);
    /* Interrupted, it goes on by itself: the call after it waits for the end, or finds the connection made. */
    if (UNINTERRUPTED(connect(fd, (struct sockaddr *)&address, sizeof address)) != 0 && errno != EISCONN) return ESP_FAIL;
    size_t sent = 0;
    while (sent < peer.input_size) {
        int n = UNINTERRUPTED(send(fd, peer.input + sent, peer.input_size - sent, 0));
        if (n <= 0) return ESP_FAIL;
        sent += n;
    }
    const bool head = peer.input_size >= 5 && !memcmp(peer.input, "HEAD ", 5);
    bool quiet = false;
    while (peer.output_size < sizeof peer.output) {
        int n = UNINTERRUPTED(recv(fd, peer.output + peer.output_size, sizeof peer.output - peer.output_size, quiet ? MSG_DONTWAIT : 0));
        if (n < 0) return quiet ? ESP_OK : ESP_FAIL;
        if (n == 0) return peer.output_size ? ESP_OK : ESP_FAIL;
        peer.output_size += n;
        if (!head && complete_http_message(false)) return ESP_OK;
        if (head && !quiet && peer.output_size >= 4 && !memcmp(peer.output + peer.output_size - 4, "\r\n\r\n", 4)) {
            /* the head of an answer to HEAD is all of it: a body that comes after it all the same is taken in 200 ms */
            vTaskDelay(pdMS_TO_TICKS(200));
            quiet = true;
        }
    }
    return ESP_ERR_INVALID_SIZE;
}

static void http_task(void *arg)
{
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    peer.error = ESP_FAIL;
    if (fd >= 0) {
        if (socket_timeout(fd, 5)) peer.error = exchange_http(fd);
        close(fd);
    }
    atomic_store(&peer.state, DONE);
    vTaskDelete(NULL);
}

dgx_tcl_status_t dgx_tcl_test_net_http_start(dgx_tcl_call_t *call, int32_t port, dgx_tcl_bytes_t data)
{
    if (port <= 0 || port > UINT16_MAX || !data.len || data.len > sizeof peer.input) return test_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&peer.state) != IDLE) return test_error(call, ESP_ERR_INVALID_STATE);
    peer.port = port;
    peer.input_size = data.len;
    peer.output_size = 0;
    memcpy(peer.input, data.data, data.len);
    atomic_store(&peer.state, RUNNING);
    if (xTaskCreate(http_task, "test_http", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        atomic_store(&peer.state, IDLE);
        return test_error(call, ESP_ERR_NO_MEM);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_test_net_http_result(dgx_tcl_call_t *call)
{
    int state = atomic_load(&peer.state);
    if (state == IDLE) return test_error(call, ESP_ERR_INVALID_STATE);
    if (state == RUNNING) return DGX_TCL_OK;
    dgx_tcl_status_t status = peer.error == ESP_OK ? dgx_tcl_return_bytes(call, peer.output, peer.output_size) : test_error(call, peer.error);
    atomic_store(&peer.state, IDLE);
    return status;
}

static esp_err_t serve_http(int fd)
{
    while (peer.output_size < sizeof peer.output) {
        int n = UNINTERRUPTED(recv(fd, peer.output + peer.output_size, sizeof peer.output - peer.output_size, 0));
        if (n <= 0) return ESP_FAIL;
        peer.output_size += n;
        if (complete_http_message(true)) break;
    }
    if (!complete_http_message(true)) return ESP_ERR_INVALID_SIZE;
    if (peer.delay) vTaskDelay(pdMS_TO_TICKS(peer.delay));
    size_t sent = 0;
    while (sent < peer.input_size) {
        int n = UNINTERRUPTED(send(fd, peer.input + sent, peer.input_size - sent, 0));
        if (n <= 0) return ESP_FAIL;
        sent += n;
    }
    return ESP_OK;
}

static void http_server_task(void *arg)
{
    int fd = UNINTERRUPTED(accept(peer.socket, NULL, NULL));
    peer.error = ESP_FAIL;
    if (fd >= 0) {
        if (socket_timeout(fd, 5)) peer.error = serve_http(fd);
        close(fd);
    }
    close(peer.socket);
    atomic_store(&peer.state, DONE);
    vTaskDelete(NULL);
}

dgx_tcl_status_t dgx_tcl_test_net_http_serve(dgx_tcl_call_t *call, int32_t port, dgx_tcl_bytes_t data, int32_t delay)
{
    if (port <= 0 || port > UINT16_MAX || !data.len || data.len > sizeof peer.input || delay < 0) return test_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&peer.state) != IDLE) return test_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return test_error(call, err);
    int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return test_error(call, ESP_FAIL);
    int reuse = 1;
    struct sockaddr_in address = local_address(port);
    if (!socket_timeout(fd, 5) || setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) ||
        bind(fd, (struct sockaddr *)&address, sizeof address) || listen(fd, 1)) {
        close(fd);
        return test_error(call, ESP_FAIL);
    }
    peer.socket = fd;
    peer.delay = delay;
    peer.input_size = data.len;
    peer.output_size = 0;
    memcpy(peer.input, data.data, data.len);
    atomic_store(&peer.state, RUNNING);
    if (xTaskCreate(http_server_task, "test_httpd", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        close(fd);
        atomic_store(&peer.state, IDLE);
        return test_error(call, ESP_ERR_NO_MEM);
    }
    return DGX_TCL_OK;
}

static esp_err_t exchange_ntp(int fd)
{
    uint8_t request[48];
    struct sockaddr_in client;
    socklen_t address_size = sizeof client;
    int n = UNINTERRUPTED(recvfrom(fd, request, sizeof request, 0, (struct sockaddr *)&client, &address_size));
    if (n != sizeof request) return ESP_ERR_TIMEOUT;
    uint8_t response[48] = {0};
    response[0] = 0x24; /* Version 4, server mode. */
    response[1] = 1;    /* Stratum 1. */
    response[2] = 4;
    response[3] = 0xfa;
    uint32_t timestamp = htonl((uint32_t)peer.seconds + UINT32_C(2208988800));
    memcpy(response + 16, &timestamp, sizeof timestamp);
    memcpy(response + 24, request + 40, 8);
    memcpy(response + 32, &timestamp, sizeof timestamp);
    memcpy(response + 40, &timestamp, sizeof timestamp);
    return sendto(fd, response, sizeof response, 0, (struct sockaddr *)&client, address_size) == sizeof response ? ESP_OK : ESP_FAIL;
}

static void ntp_task(void *arg)
{
    peer.error = exchange_ntp(peer.socket);
    close(peer.socket);
    atomic_store(&peer.state, DONE);
    vTaskDelete(NULL);
}

dgx_tcl_status_t dgx_tcl_test_net_ntp_start(dgx_tcl_call_t *call, int32_t seconds)
{
    if (seconds <= 0) return test_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&peer.state) != IDLE) return test_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return test_error(call, err);
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return test_error(call, ESP_FAIL);
    struct sockaddr_in address = local_address(123);
    if (!socket_timeout(fd, 12) || bind(fd, (struct sockaddr *)&address, sizeof address) != 0) {
        close(fd);
        return test_error(call, ESP_FAIL);
    }
    peer.socket = fd;
    peer.seconds = seconds;
    atomic_store(&peer.state, RUNNING);
    if (xTaskCreate(ntp_task, "test_ntp", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        close(fd);
        atomic_store(&peer.state, IDLE);
        return test_error(call, ESP_ERR_NO_MEM);
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_test_net_ntp_done(dgx_tcl_call_t *call)
{
    int state = atomic_load(&peer.state);
    if (state == IDLE) return test_error(call, ESP_ERR_INVALID_STATE);
    if (state == RUNNING) return dgx_tcl_return_bool(call, false);
    esp_err_t err = peer.error;
    atomic_store(&peer.state, IDLE);
    return err == ESP_OK ? dgx_tcl_return_bool(call, true) : test_error(call, err);
}

dgx_tcl_status_t network_fixture_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_test_net_commands, NULL);
}
