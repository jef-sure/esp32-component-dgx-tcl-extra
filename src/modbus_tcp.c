#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "socket_priv.h"
#include "io.h"
#include "modbus_priv.h"
#include "tcp_connect.h"
#include "extra_modbus_tcp_client_tcl.h"

/* Connection setup runs in the network worker; requests are sent and
 * answered from the waiting script over the non-blocking socket. */
struct dgx_tcl_modbus_tcp_client {
    modbus_link_t link;
    extra_io_worker_t *worker;
    pthread_mutex_t lock;
    atomic_int fd;
    atomic_bool connecting;
    atomic_bool cancel_connect;
    int family;
    uint16_t transaction;
    /* The stream is kept across requests: an answer that arrives after its
     * request timed out is read and dropped by its transaction number. */
    size_t buffered;
    uint8_t stream[MODBUS_PDU_MAX + 7];
};

enum {PHASE_IDLE, PHASE_SENDING, PHASE_RECEIVING};

static uint16_t be16(const uint8_t *bytes) {return (uint16_t)(bytes[0] << 8 | bytes[1]);}

static void close_connection(dgx_tcl_modbus_tcp_client_t *client)
{
    pthread_mutex_lock(&client->lock);
    atomic_store(&client->cancel_connect, true);
    int fd = atomic_exchange(&client->fd, -1);
    pthread_mutex_unlock(&client->lock);
    if (fd >= 0) close(fd);
    client->buffered = 0;
}

static void release_client(modbus_link_t *link)
{
    dgx_tcl_modbus_tcp_client_t *client = (dgx_tcl_modbus_tcp_client_t *)link;
    extra_io_release(client->worker);
    pthread_mutex_destroy(&client->lock);
    free(client);
}

void dgx_tcl_modbus_tcp_client_free(dgx_tcl_modbus_tcp_client_t *client)
{
    close_connection(client);
    modbus_link_release(&client->link);
}

static esp_err_t step(modbus_link_t *link, modbus_request_t *request)
{
    dgx_tcl_modbus_tcp_client_t *client = (dgx_tcl_modbus_tcp_client_t *)link;
    int fd = atomic_load(&client->fd);
    if (fd < 0) return ESP_ERR_INVALID_STATE;
    if (request->phase == PHASE_IDLE) {
        uint16_t transaction = ++client->transaction;
        size_t length = request->request_size + 1;
        uint8_t *frame = request->frame;
        frame[0] = (uint8_t)(transaction >> 8);
        frame[1] = (uint8_t)transaction;
        frame[2] = frame[3] = 0;
        frame[4] = (uint8_t)(length >> 8);
        frame[5] = (uint8_t)length;
        frame[6] = request->unit;
        memcpy(frame + 7, request->pdu, request->request_size);
        request->mark = transaction;
        request->sent = 0;
        modbus_request_sending(request, esp_timer_get_time());
        request->phase = PHASE_SENDING;
    }
    if (request->phase == PHASE_SENDING) {
        size_t total = request->request_size + 7;
        int n = send(fd, request->frame + request->sent, total - request->sent, MSG_DONTWAIT);
        if (n < 0) {
            if (extra_socket_would_block(errno)) return ESP_ERR_NOT_FINISHED;
            close_connection(client);
            return ESP_FAIL;
        }
        request->sent += n;
        if (request->sent < total) return ESP_ERR_NOT_FINISHED;
        request->phase = PHASE_RECEIVING;
    }
    /* One read per entry: a server that keeps sending answers to other
     * transactions must not hold the script past its timeout. */
    for (bool read = false;; read = true) {
        while (client->buffered >= 7) {
            size_t length = be16(client->stream + 4);
            if (be16(client->stream + 2) != 0 || length < 2 || length > MODBUS_PDU_MAX + 1) {
                close_connection(client);
                return ESP_ERR_INVALID_RESPONSE;
            }
            size_t total = 6 + length;
            if (client->buffered < total) break;
            bool ours = be16(client->stream) == (uint16_t)request->mark;
            if (ours) {
                if (client->stream[6] != request->unit) {
                    close_connection(client);
                    return ESP_ERR_INVALID_RESPONSE;
                }
                request->response_size = length - 1;
                memcpy(request->response, client->stream + 7, request->response_size);
            }
            client->buffered -= total;
            memmove(client->stream, client->stream + total, client->buffered);
            if (ours) return ESP_OK;
        }
        if (read) return ESP_ERR_NOT_FINISHED;
        int n = recv(fd, client->stream + client->buffered, sizeof client->stream - client->buffered, MSG_DONTWAIT);
        if (n > 0) {
            client->buffered += n;
            continue;
        }
        if (n < 0 && extra_socket_would_block(errno)) return ESP_ERR_NOT_FINISHED;
        /* The server closed the connection or it failed. */
        close_connection(client);
        return n == 0 ? ESP_ERR_INVALID_STATE : ESP_FAIL;
    }
}

static void abort_request(modbus_link_t *link, modbus_request_t *request)
{
    dgx_tcl_modbus_tcp_client_t *client = (dgx_tcl_modbus_tcp_client_t *)link;
    /* A request cut off in the middle would corrupt the stream. */
    if (request->phase == PHASE_SENDING && request->sent) close_connection(client);
}

static const modbus_ops_t tcp_ops = {.step = step, .abort = abort_request, .release = release_client};

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_new(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_family_t family)
{
    int af = family == DGX_TCL_MODBUS_TCP_CLIENT_FAMILY_IPV6 ? AF_INET6 : AF_INET;
#if !LWIP_IPV6
    if (af == AF_INET6) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return extra_error(call, err);
    dgx_tcl_modbus_tcp_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    if (pthread_mutex_init(&client->lock, NULL) != 0) {
        free(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    client->worker = extra_io_acquire_network();
    if (!client->worker) {
        pthread_mutex_destroy(&client->lock);
        free(client);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    modbus_link_init(&client->link, &tcp_ops, false);
    client->family = af;
    atomic_init(&client->fd, -1);
    atomic_init(&client->connecting, false);
    atomic_init(&client->cancel_connect, false);
    return dgx_tcl_return_instance(call, client);
}

static bool connect_cancelled(void *arg)
{
    extra_io_job_t *job = arg;
    dgx_tcl_modbus_tcp_client_t *client = job->object;
    return atomic_load(&job->cancelled) || atomic_load(&client->cancel_connect);
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    dgx_tcl_modbus_tcp_client_t *client = job->object;
    if (connect_cancelled(job)) return ESP_ERR_INVALID_STATE;
    esp_err_t err;
    int fd = extra_tcp_connect(client->family, (char *)job->data, (uint16_t)job->argument,
        extra_socket_deadline(job->timeout), connect_cancelled, job, &err);
    pthread_mutex_lock(&client->lock);
    bool cancelled = connect_cancelled(job);
    if (fd >= 0 && !cancelled) {
        int on = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        atomic_store(&client->fd, fd);
    }
    pthread_mutex_unlock(&client->lock);
    if (cancelled) {
        if (fd >= 0) close(fd);
        return ESP_ERR_INVALID_STATE;
    }
    return err;
}

static void release_connect(void *object)
{
    dgx_tcl_modbus_tcp_client_t *client = object;
    atomic_store(&client->connecting, false);
    modbus_link_release(&client->link);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_connect(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    dgx_tcl_str_t host, int32_t port, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (!host.len || memchr(host.text, '\0', host.len) || port <= 0 || port > UINT16_MAX || timeout <= 0)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->fd) >= 0 || atomic_load(&self->connecting) || self->link.busy)
        return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("Modbus TCP connection requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, host.len + 1, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    memcpy(job->data, host.text, host.len);
    job->argument = port;
    job->timeout = timeout;
    job->run = run_connect;
    job->object = self;
    job->release = release_connect;
    self->buffered = 0;
    atomic_store(&self->cancel_connect, false);
    atomic_store(&self->connecting, true);
    atomic_fetch_add(&self->link.refs, 1);
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_close(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self)
{
    if (self->link.busy) return extra_error(call, ESP_ERR_INVALID_STATE);
    close_connection(self);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_connected(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&self->fd) >= 0);
}

static dgx_tcl_status_t check_connected(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self)
{
    return atomic_load(&self->fd) >= 0 ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
}

#define LINK(self) ((self) ? &(self)->link : NULL)
#define BEGIN(self) \
    if (call->entry) return modbus_resume(call, LINK(self)); \
    if (check_connected(call, self) != DGX_TCL_OK) return DGX_TCL_ERROR

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_read_coils(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    BEGIN(self);
    return modbus_read_bits(call, &self->link, 1, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_read_discrete_inputs(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    BEGIN(self);
    return modbus_read_bits(call, &self->link, 2, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_read_holding_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    BEGIN(self);
    return modbus_read_registers(call, &self->link, 3, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_read_input_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    BEGIN(self);
    return modbus_read_registers(call, &self->link, 4, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_write_coil(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, bool value, int32_t timeout)
{
    BEGIN(self);
    return modbus_write_coil(call, &self->link, unit, address, value, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_write_register(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, int32_t value, int32_t timeout)
{
    BEGIN(self);
    return modbus_write_register(call, &self->link, unit, address, value, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_write_coils(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, dgx_tcl_list_t values, int32_t timeout)
{
    BEGIN(self);
    return modbus_write_coils(call, &self->link, unit, address, values, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_write_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t address, dgx_tcl_list_t values, int32_t timeout)
{
    BEGIN(self);
    return modbus_write_registers(call, &self->link, unit, address, values, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_request(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self,
    int32_t unit, int32_t function, dgx_tcl_bytes_t data, int32_t timeout)
{
    BEGIN(self);
    return modbus_raw(call, &self->link, unit, function, data, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_tcp_client_modbus_tcp_client_busy(dgx_tcl_call_t *call, dgx_tcl_modbus_tcp_client_t *self)
{
    return dgx_tcl_return_bool(call, self->link.busy);
}

dgx_tcl_status_t dgx_tcl_extra_modbus_tcp_client_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_modbus_tcp_client_commands, NULL);
}
