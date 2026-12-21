#include <stdio.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "socket_priv.h"
#include "io.h"
#include "extra_udp_socket_tcl.h"

struct dgx_tcl_udp_socket {
    int fd;
    int family;
    extra_io_worker_t *worker;
    atomic_uint refs;
    atomic_bool sending;
    atomic_bool closing;
};

typedef struct {
    size_t host_size;
    size_t size;
    int port;
    char data[];
} datagram_t;

typedef struct {
    int64_t deadline;
    uint8_t bytes[];
} receive_t;

static void release_socket(dgx_tcl_udp_socket_t *sock)
{
    if (atomic_fetch_sub(&sock->refs, 1) != 1) return;
    close(sock->fd);
    if (sock->worker) extra_io_release(sock->worker);
    free(sock);
}

void dgx_tcl_udp_socket_free(dgx_tcl_udp_socket_t *sock)
{
    atomic_store(&sock->closing, true);
    release_socket(sock);
}

dgx_tcl_status_t dgx_tcl_udp_socket_udp_socket_new(dgx_tcl_call_t *call, dgx_tcl_udp_socket_family_t family,
    dgx_tcl_str_t address, int32_t port, bool broadcast)
{
    int af = family == DGX_TCL_UDP_SOCKET_FAMILY_IPV6 ? AF_INET6 : AF_INET;
    if (port < 0 || port > UINT16_MAX || (broadcast && af != AF_INET)) return extra_error(call, ESP_ERR_INVALID_ARG);
    struct sockaddr_storage storage;
    socklen_t length;
    if (!extra_socket_address(af, address, port, &storage, &length)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return extra_error(call, err);
    dgx_tcl_udp_socket_t *sock = calloc(1, sizeof *sock);
    if (!sock) return extra_error(call, ESP_ERR_NO_MEM);
    sock->family = af;
    atomic_init(&sock->refs, 1);
    atomic_init(&sock->sending, false);
    atomic_init(&sock->closing, false);
    sock->fd = socket(af, SOCK_DGRAM, IPPROTO_UDP);
    if (sock->fd < 0) {int error = errno; free(sock); return extra_socket_error(call, error);}
    int enable = 1;
    if (fcntl(sock->fd, F_SETFL, O_NONBLOCK) || (broadcast && setsockopt(sock->fd, SOL_SOCKET, SO_BROADCAST, &enable, sizeof enable)) ||
        bind(sock->fd, (struct sockaddr *)&storage, length)) {
        int error = errno;
        release_socket(sock);
        return extra_socket_error(call, error);
    }
    sock->worker = extra_io_acquire_network();
    if (!sock->worker) {release_socket(sock); return extra_error(call, ESP_ERR_NO_MEM);}
    return dgx_tcl_return_instance(call, sock);
}

dgx_tcl_status_t dgx_tcl_udp_socket_udp_socket_local(dgx_tcl_call_t *call, dgx_tcl_udp_socket_t *self)
{
    struct sockaddr_storage storage;
    socklen_t length = sizeof storage;
    if (getsockname(self->fd, (struct sockaddr *)&storage, &length)) return extra_socket_error(call, errno);
    return extra_socket_endpoint(call, &storage);
}

static bool cancelled(extra_io_job_t *job)
{
    dgx_tcl_udp_socket_t *sock = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&sock->closing);
}

static esp_err_t run_send(extra_io_job_t *job)
{
    dgx_tcl_udp_socket_t *sock = job->object;
    datagram_t *packet = (datagram_t *)job->data;
    if (cancelled(job)) return ESP_ERR_INVALID_STATE;
    int64_t deadline = extra_socket_deadline(job->timeout);
    char port[8];
    snprintf(port, sizeof port, "%u", (unsigned)packet->port);
    struct addrinfo hints = {.ai_family = sock->family, .ai_socktype = SOCK_DGRAM};
    struct addrinfo *addresses;
    if (getaddrinfo(packet->data, port, &hints, &addresses)) return ESP_ERR_NOT_FOUND;
    esp_err_t err = ESP_FAIL;
    for (struct addrinfo *address = addresses; address && !cancelled(job); address = address->ai_next) {
        do {
            int sent = sendto(sock->fd, packet->data + packet->host_size + 1, packet->size, 0, address->ai_addr, address->ai_addrlen);
            if (sent >= 0) {err = (size_t)sent == packet->size ? ESP_OK : ESP_ERR_INVALID_SIZE; break;}
            /* lwIP reports a full send path as ENOMEM or ENOBUFS, not EAGAIN. */
            if (!extra_socket_would_block(errno) && errno != ENOMEM && errno != ENOBUFS) break;
            if (esp_timer_get_time() >= deadline) {err = ESP_ERR_TIMEOUT; break;}
            vTaskDelay(1);
        } while (!cancelled(job));
        if (err == ESP_OK || err == ESP_ERR_TIMEOUT || err == ESP_ERR_INVALID_SIZE) break;
    }
    freeaddrinfo(addresses);
    return cancelled(job) ? ESP_ERR_INVALID_STATE : err;
}

static void release_job(void *object)
{
    dgx_tcl_udp_socket_t *sock = object;
    atomic_store(&sock->sending, false);
    release_socket(sock);
}

static dgx_tcl_status_t send_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    datagram_t *packet = (datagram_t *)job->data;
    return dgx_tcl_return_int(call, packet->size);
}

dgx_tcl_status_t dgx_tcl_udp_socket_udp_socket_send(dgx_tcl_call_t *call, dgx_tcl_udp_socket_t *self,
    dgx_tcl_str_t host, int32_t port, dgx_tcl_bytes_t data, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (!host.len || memchr(host.text, '\0', host.len) || port <= 0 || port > UINT16_MAX || data.len > 65507 || timeout < -1)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->sending)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("UDP send requires a script that can wait"));
    if (host.len > SIZE_MAX - sizeof(datagram_t) - 1 - data.len) return extra_error(call, ESP_ERR_INVALID_SIZE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(datagram_t) + host.len + 1 + data.len, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    datagram_t *packet = (datagram_t *)job->data;
    packet->host_size = host.len;
    packet->size = data.len;
    packet->port = port;
    memcpy(packet->data, host.text, host.len);
    if (data.len) memcpy(packet->data + host.len + 1, data.data, data.len);
    atomic_store(&self->sending, true);
    atomic_fetch_add(&self->refs, 1);
    job->object = self;
    job->release = release_job;
    job->run = run_send;
    job->result = send_result;
    job->timeout = timeout;
    return extra_io_submit(call, self->worker, job);
}

static void finish(dgx_tcl_call_t *call) {free((void *)call->state); call->state = 0;}

dgx_tcl_status_t dgx_tcl_udp_socket_udp_socket_receive(dgx_tcl_call_t *call, dgx_tcl_udp_socket_t *self, int32_t max_size, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        finish(call);
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    receive_t *state = (receive_t *)call->state;
    if (!call->entry) {
        if (max_size <= 0 || max_size > 65507 || timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("UDP receive requires a script that can wait"));
        state = malloc(sizeof *state + max_size);
        if (!state) return extra_error(call, ESP_ERR_NO_MEM);
        state->deadline = extra_socket_deadline(timeout);
        call->state = (uintptr_t)state;
    }
    struct sockaddr_storage address;
    struct iovec vec = {.iov_base = state->bytes, .iov_len = max_size};
    struct msghdr message = {.msg_name = &address, .msg_namelen = sizeof address, .msg_iov = &vec, .msg_iovlen = 1};
    int n = recvmsg(self->fd, &message, 0);
    dgx_tcl_status_t result = DGX_TCL_OK;
    if (n < 0) {
        if (extra_socket_would_block(errno)) {
            if (esp_timer_get_time() < state->deadline) return dgx_tcl_wait_ms(call, 1);
        } else result = extra_socket_error(call, errno);
    } else if (message.msg_flags & MSG_TRUNC || n > max_size) result = extra_error(call, ESP_ERR_INVALID_SIZE);
    else {
        result = extra_socket_endpoint(call, &address);
        if (result == DGX_TCL_OK && (dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK ||
            dgx_tcl_append_bytes(call, state->bytes, n) != DGX_TCL_OK)) result = DGX_TCL_ERROR;
    }
    finish(call);
    return result;
}

dgx_tcl_status_t dgx_tcl_extra_udp_socket_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_udp_socket_commands, NULL);
}
