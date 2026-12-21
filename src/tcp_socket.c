#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "socket_priv.h"
#include "io.h"
#include "extra_tcp_socket_tcl.h"

struct dgx_tcl_tcp_socket {
    atomic_int fd;
    int family;
    extra_io_worker_t *worker;
    pthread_mutex_t lock;
    atomic_uint refs;
    atomic_bool connecting;
    atomic_bool cancel_connect;
    bool listening;
    bool eof;
    unsigned generation;
};

typedef struct {
    int64_t deadline;
    unsigned generation;
    size_t transferred;
    uint8_t bytes[];
} socket_wait_t;

static dgx_tcl_tcp_socket_t *new_socket(int family, int fd)
{
    dgx_tcl_tcp_socket_t *sock = calloc(1, sizeof *sock);
    if (!sock) return NULL;
    if (pthread_mutex_init(&sock->lock, NULL) != 0) {free(sock); return NULL;}
    sock->worker = extra_io_acquire_network();
    if (!sock->worker) {pthread_mutex_destroy(&sock->lock); free(sock); return NULL;}
    sock->family = family;
    atomic_init(&sock->fd, fd);
    atomic_init(&sock->refs, 1);
    atomic_init(&sock->connecting, false);
    atomic_init(&sock->cancel_connect, false);
    return sock;
}

static void close_socket(dgx_tcl_tcp_socket_t *sock)
{
    pthread_mutex_lock(&sock->lock);
    atomic_store(&sock->cancel_connect, true);
    int fd = atomic_exchange(&sock->fd, -1);
    pthread_mutex_unlock(&sock->lock);
    if (fd >= 0) close(fd);
    sock->listening = false;
    sock->eof = false;
    ++sock->generation;
}

static void release_socket(dgx_tcl_tcp_socket_t *sock)
{
    if (atomic_fetch_sub(&sock->refs, 1) != 1) return;
    extra_io_release(sock->worker);
    pthread_mutex_destroy(&sock->lock);
    free(sock);
}

void dgx_tcl_tcp_socket_free(dgx_tcl_tcp_socket_t *sock)
{
    close_socket(sock);
    release_socket(sock);
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_new(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_family_t family)
{
    int af = family == DGX_TCL_TCP_SOCKET_FAMILY_IPV6 ? AF_INET6 : AF_INET;
#if !LWIP_IPV6
    if (af == AF_INET6) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return extra_error(call, err);
    dgx_tcl_tcp_socket_t *sock = new_socket(af, -1);
    return sock ? dgx_tcl_return_instance(call, sock) : extra_error(call, ESP_ERR_NO_MEM);
}

static bool connect_cancelled(extra_io_job_t *job)
{
    dgx_tcl_tcp_socket_t *sock = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&sock->cancel_connect);
}

static int connect_one(extra_io_job_t *job, const struct addrinfo *address, int64_t deadline)
{
    int fd = socket(address->ai_family, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {close(fd); return -1;}
    if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) return fd;
    if (errno == EINPROGRESS || extra_socket_would_block(errno)) {
        while (!connect_cancelled(job) && esp_timer_get_time() < deadline) {
            fd_set writable, errors;
            FD_ZERO(&writable); FD_SET(fd, &writable);
            FD_ZERO(&errors); FD_SET(fd, &errors);
            struct timeval delay = {.tv_usec = 20000};
            int n = select(fd + 1, NULL, &writable, &errors, &delay);
            if (n < 0 && !extra_socket_would_block(errno)) break;
            if (n > 0) {
                int problem;
                socklen_t size = sizeof problem;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &problem, &size) == 0 && !problem) return fd;
                break;
            }
        }
    }
    close(fd);
    return -1;
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    dgx_tcl_tcp_socket_t *sock = job->object;
    if (connect_cancelled(job)) return ESP_ERR_INVALID_STATE;
    int64_t deadline = extra_socket_deadline(job->timeout);
    char port[8];
    snprintf(port, sizeof port, "%u", (unsigned)job->argument);
    struct addrinfo hints = {.ai_family = sock->family, .ai_socktype = SOCK_STREAM};
    struct addrinfo *addresses;
    if (getaddrinfo((char *)job->data, port, &hints, &addresses)) return ESP_ERR_NOT_FOUND;
    int fd = -1;
    for (struct addrinfo *address = addresses; address && !connect_cancelled(job) && esp_timer_get_time() < deadline; address = address->ai_next) {
        fd = connect_one(job, address, deadline);
        if (fd >= 0) break;
    }
    freeaddrinfo(addresses);
    pthread_mutex_lock(&sock->lock);
    bool cancelled = connect_cancelled(job);
    if (fd >= 0 && !cancelled) atomic_store(&sock->fd, fd);
    pthread_mutex_unlock(&sock->lock);
    if (cancelled) {if (fd >= 0) close(fd); return ESP_ERR_INVALID_STATE;}
    if (fd < 0) return esp_timer_get_time() >= deadline ? ESP_ERR_TIMEOUT : ESP_FAIL;
    return ESP_OK;
}

static void release_connect(void *object)
{
    dgx_tcl_tcp_socket_t *sock = object;
    atomic_store(&sock->connecting, false);
    release_socket(sock);
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_connect(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self,
    dgx_tcl_str_t host, int32_t port, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (!host.len || memchr(host.text, '\0', host.len) || port <= 0 || port > UINT16_MAX || timeout <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->fd) >= 0 || atomic_load(&self->connecting)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("TCP connection requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, host.len + 1, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    memcpy(job->data, host.text, host.len);
    job->argument = port;
    job->timeout = timeout;
    job->run = run_connect;
    job->object = self;
    job->release = release_connect;
    atomic_store(&self->cancel_connect, false);
    atomic_store(&self->connecting, true);
    atomic_fetch_add(&self->refs, 1);
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_listen(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self,
    dgx_tcl_str_t address, int32_t port, int32_t backlog)
{
    if (port < 0 || port > UINT16_MAX || backlog <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->fd) >= 0 || atomic_load(&self->connecting)) return extra_error(call, ESP_ERR_INVALID_STATE);
    struct sockaddr_storage storage;
    socklen_t length;
    if (!extra_socket_address(self->family, address, port, &storage, &length)) return extra_error(call, ESP_ERR_INVALID_ARG);
    int fd = socket(self->family, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return extra_socket_error(call, errno);
    int reuse = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) || fcntl(fd, F_SETFL, O_NONBLOCK) ||
        bind(fd, (struct sockaddr *)&storage, length) || listen(fd, backlog)) {
        int error = errno;
        close(fd);
        return extra_socket_error(call, error);
    }
    self->listening = true;
    atomic_store(&self->fd, fd);
    return DGX_TCL_OK;
}

static dgx_tcl_status_t wait_begin(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *sock, int32_t timeout, size_t size)
{
    if (timeout < -1 || size > SIZE_MAX - sizeof(socket_wait_t)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&sock->fd) < 0) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("TCP operation requires a script that can wait"));
    socket_wait_t *wait = calloc(1, sizeof *wait + size);
    if (!wait) return extra_error(call, ESP_ERR_NO_MEM);
    wait->deadline = extra_socket_deadline(timeout);
    wait->generation = sock->generation;
    call->state = (uintptr_t)wait;
    return DGX_TCL_OK;
}

static void wait_end(dgx_tcl_call_t *call) {free((void *)call->state); call->state = 0;}

static bool wait_valid(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *sock)
{
    socket_wait_t *wait = (socket_wait_t *)call->state;
    return sock && wait->generation == sock->generation && atomic_load(&sock->fd) >= 0;
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_accept(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self, dgx_tcl_str_t client, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {wait_end(call); return DGX_TCL_OK;}
    if (!call->entry) {
        if (!self->listening) return extra_error(call, ESP_ERR_INVALID_STATE);
        dgx_tcl_status_t status = wait_begin(call, self, timeout, 0);
        if (status != DGX_TCL_OK) return status;
    }
    if (!wait_valid(call, self)) {wait_end(call); return extra_error(call, ESP_ERR_INVALID_STATE);}
    socket_wait_t *wait = (socket_wait_t *)call->state;
    int fd = accept(atomic_load(&self->fd), NULL, NULL);
    if (fd < 0 && extra_socket_would_block(errno) && esp_timer_get_time() < wait->deadline) return dgx_tcl_wait_ms(call, 1);
    int error = errno;
    wait_end(call);
    if (fd < 0) return extra_socket_would_block(error) ? extra_error(call, ESP_ERR_TIMEOUT) : extra_socket_error(call, error);
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {error = errno; close(fd); return extra_socket_error(call, error);}
    dgx_tcl_tcp_socket_t *accepted = new_socket(self->family, fd);
    if (!accepted) {close(fd); return extra_error(call, ESP_ERR_NO_MEM);}
    return dgx_tcl_return_instance(call, accepted);
}

static dgx_tcl_status_t endpoint(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self, bool peer)
{
    int fd = atomic_load(&self->fd);
    if (fd < 0) return extra_error(call, ESP_ERR_INVALID_STATE);
    struct sockaddr_storage address;
    socklen_t size = sizeof address;
    int result = peer ? getpeername(fd, (struct sockaddr *)&address, &size) : getsockname(fd, (struct sockaddr *)&address, &size);
    return result ? extra_socket_error(call, errno) : extra_socket_endpoint(call, &address);
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_local(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self) {return endpoint(call, self, false);}
dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_peer(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self) {return endpoint(call, self, true);}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_read(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self, int32_t count, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {wait_end(call); return DGX_TCL_OK;}
    if (!call->entry) {
        if (count < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!count) return dgx_tcl_return_bytes(call, NULL, 0);
        if (self->listening) return extra_error(call, ESP_ERR_INVALID_STATE);
        dgx_tcl_status_t status = wait_begin(call, self, timeout, count);
        if (status != DGX_TCL_OK) return status;
    }
    if (!wait_valid(call, self)) {wait_end(call); return extra_error(call, ESP_ERR_INVALID_STATE);}
    socket_wait_t *wait = (socket_wait_t *)call->state;
    int n = recv(atomic_load(&self->fd), wait->bytes + wait->transferred, count - wait->transferred, 0);
    if (n > 0) wait->transferred += n;
    else if (!n) self->eof = true;
    else if (!extra_socket_would_block(errno)) {int error = errno; wait_end(call); return extra_socket_error(call, error);}
    if (!self->eof && wait->transferred < (size_t)count && esp_timer_get_time() < wait->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = dgx_tcl_return_bytes(call, wait->bytes, wait->transferred);
    wait_end(call);
    return status;
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_write(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self, dgx_tcl_bytes_t data, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {wait_end(call); return DGX_TCL_OK;}
    if (!call->entry) {
        if (data.len > INT32_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (!data.len) return dgx_tcl_return_int(call, 0);
        if (self->listening) return extra_error(call, ESP_ERR_INVALID_STATE);
        dgx_tcl_status_t status = wait_begin(call, self, timeout, 0);
        if (status != DGX_TCL_OK) return status;
    }
    if (!wait_valid(call, self)) {wait_end(call); return extra_error(call, ESP_ERR_INVALID_STATE);}
    socket_wait_t *wait = (socket_wait_t *)call->state;
    int n = send(atomic_load(&self->fd), data.data + wait->transferred, data.len - wait->transferred, 0);
    if (n > 0) wait->transferred += n;
    else if (n < 0 && !extra_socket_would_block(errno)) {int error = errno; wait_end(call); return extra_socket_error(call, error);}
    if (wait->transferred < data.len && esp_timer_get_time() < wait->deadline) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = dgx_tcl_return_int(call, wait->transferred);
    wait_end(call);
    return status;
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_eof(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self)
{
    return dgx_tcl_return_bool(call, self->eof);
}

dgx_tcl_status_t dgx_tcl_tcp_socket_tcp_socket_close(dgx_tcl_call_t *call, dgx_tcl_tcp_socket_t *self)
{
    close_socket(self);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_tcp_socket_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_tcp_socket_commands, NULL);
}
