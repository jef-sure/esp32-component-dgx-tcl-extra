#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "esp_timer.h"
#include "modbus_priv.h"
#include "rs485_line.h"
#include "extra_modbus_rtu_client_tcl.h"

/* The line is polled from the waiting script: a request holds neither a
 * worker nor the interpreter's task while the server answers. */
struct dgx_tcl_modbus_rtu_client {
    modbus_link_t link;
    uart_port_t port;
    int64_t idle_until;
    int32_t gap;
    int32_t silence;
    int32_t turnaround;
};

enum {PHASE_IDLE, PHASE_SENDING, PHASE_RECEIVING};

/* The driver moves received bytes out of the FIFO when this many are
 * waiting or after this many characters of silence. */
#define RX_FULL_THRESHOLD 8
#define RX_TIMEOUT_CHARACTERS 2

/* A serial frame holds the unit address, a PDU and the CRC: 256 bytes. */
#define RTU_FRAME_MAX (MODBUS_PDU_MAX + 3)
/* One byte more than a frame is read to tell a full frame from a longer one. */
_Static_assert(sizeof ((modbus_request_t *)0)->frame > RTU_FRAME_MAX, "RTU frame buffer");

static uint16_t crc16(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xffff;
    while (size--) {
        crc ^= *data++;
        for (int bit = 0; bit < 8; ++bit) crc = crc & 1 ? (crc >> 1) ^ 0xa001 : crc >> 1;
    }
    return crc;
}

static void release_client(modbus_link_t *link)
{
    dgx_tcl_modbus_rtu_client_t *client = (dgx_tcl_modbus_rtu_client_t *)link;
    uart_driver_delete(client->port);
    free(client);
}

void dgx_tcl_modbus_rtu_client_free(dgx_tcl_modbus_rtu_client_t *client)
{
    modbus_link_release(&client->link);
}

static bool frame_valid(const uint8_t *frame, size_t size)
{
    return size >= 4 && crc16(frame, size - 2) == (uint16_t)(frame[size - 2] | frame[size - 1] << 8);
}

static esp_err_t finish_frame(dgx_tcl_modbus_rtu_client_t *client, modbus_request_t *request, size_t size, int64_t now)
{
    client->idle_until = now + client->gap;
    if (!frame_valid(request->frame, size)) return ESP_ERR_INVALID_CRC;
    request->response_size = size - 3;
    memcpy(request->response, request->frame + 1, request->response_size);
    return ESP_OK;
}

static esp_err_t step(modbus_link_t *link, modbus_request_t *request)
{
    dgx_tcl_modbus_rtu_client_t *client = (dgx_tcl_modbus_rtu_client_t *)link;
    int64_t now = esp_timer_get_time();
    if (request->phase == PHASE_IDLE) {
        if (now < client->idle_until) return ESP_ERR_NOT_FINISHED;
        request->frame[0] = request->unit;
        memcpy(request->frame + 1, request->pdu, request->request_size);
        uint16_t crc = crc16(request->frame, request->request_size + 1);
        request->frame[request->request_size + 1] = (uint8_t)crc;
        request->frame[request->request_size + 2] = (uint8_t)(crc >> 8);
        /* Drop a late answer to an earlier request that timed out. */
        uart_flush_input(client->port);
        /* The frame fits the driver's transmit buffer, so this only copies. */
        if (uart_write_bytes(client->port, request->frame, request->request_size + 3) < 0) return ESP_FAIL;
        modbus_request_sending(request, now);
        request->phase = PHASE_SENDING;
        /* The interrupt moves the frame into the FIFO; until then the
         * transmitter still looks idle. Check for the end on a later entry. */
        return ESP_ERR_NOT_FINISHED;
    }
    if (request->phase == PHASE_SENDING) {
        esp_err_t err = uart_wait_tx_done(client->port, 0);
        if (err == ESP_ERR_TIMEOUT) return ESP_ERR_NOT_FINISHED;
        if (err != ESP_OK) return err;
        if (request->broadcast) {
            /* Give the servers time to act on a request nobody answers. */
            client->idle_until = now + (int64_t)client->turnaround * 1000;
            return ESP_OK;
        }
        request->phase = PHASE_RECEIVING;
        request->mark = now;
        request->received = 0;
    }
    size_t room = RTU_FRAME_MAX + 1 - request->received;
    int n = room ? uart_read_bytes(client->port, request->frame + request->received, room, 0) : 0;
    if (n < 0) return ESP_FAIL;
    if (n > 0) {
        request->received += n;
        /* The time the bytes were in hand: a read begun before the timeout may
         * finish after it, and only bytes read before it may outlive it. */
        request->mark = now = esp_timer_get_time();
    }
    /* A server that is not addressed stays silent, so bytes before the
     * unit address are noise, such as a glitch when a transmitter turns on. */
    if (request->received && request->frame[0] != request->unit) {
        const uint8_t *start = memchr(request->frame + 1, request->unit, request->received - 1);
        size_t skip = start ? (size_t)(start - request->frame) : request->received;
        request->received -= skip;
        memmove(request->frame, request->frame + skip, request->received);
        if (!request->received) return ESP_ERR_NOT_FINISHED;
    }
    int size = request->received ? modbus_response_size(request, request->frame + 1, request->received - 1) : 0;
    if (size > 0) {
        size_t total = (size_t)size + 3;
        /* The byte count of a read answer comes from the server. */
        if (total > RTU_FRAME_MAX) return ESP_ERR_INVALID_RESPONSE;
        /* A frame ends with silence: bytes that follow without it make the
         * frame longer than its own length says. */
        if (request->received > total) return ESP_ERR_INVALID_SIZE;
        if (request->received == total) {
            if (now - request->mark >= client->silence) return finish_frame(client, request, total, now);
            /* Only an answer read whole before the timeout outlives it. */
            if (request->mark < request->deadline) request->ending = true;
        }
    } else if (size < 0) {
        /* The length of an arbitrary function is unknown: the frame ends with
         * a silence longer than the driver takes to deliver waiting bytes. */
        if (request->received > RTU_FRAME_MAX) return ESP_ERR_INVALID_SIZE;
        if (request->received >= 4 && now - request->mark >= client->silence) return finish_frame(client, request, request->received, now);
    }
    return ESP_ERR_NOT_FINISHED;
}

static void abort_request(modbus_link_t *link, modbus_request_t *request)
{
    dgx_tcl_modbus_rtu_client_t *client = (dgx_tcl_modbus_rtu_client_t *)link;
    /* A slow server may still answer; keep the line quiet for the turnaround
     * so that answer is flushed before the next request instead of taken for
     * its answer, and does not collide with it. */
    int64_t idle = esp_timer_get_time() + (request->phase != PHASE_IDLE ? (int64_t)client->turnaround * 1000 : client->gap);
    if (idle > client->idle_until) client->idle_until = idle;
}

static const modbus_ops_t rtu_ops = {.step = step, .abort = abort_request, .release = release_client};

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_new(dgx_tcl_call_t *call, int32_t port, int32_t tx, int32_t rx,
    int32_t rts, int32_t baud, int32_t bits, dgx_tcl_modbus_rtu_client_parity_t parity, dgx_tcl_modbus_rtu_client_stop_t stop,
    bool invert_rts, int32_t turnaround)
{
    if (turnaround < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_modbus_rtu_client_t *client = calloc(1, sizeof *client);
    if (!client) return extra_error(call, ESP_ERR_NO_MEM);
    esp_err_t err = extra_rs485_open(port, tx, rx, rts, baud, bits,
        parity == DGX_TCL_MODBUS_RTU_CLIENT_PARITY_EVEN ? UART_PARITY_EVEN :
        parity == DGX_TCL_MODBUS_RTU_CLIENT_PARITY_ODD ? UART_PARITY_ODD : UART_PARITY_DISABLE,
        stop == DGX_TCL_MODBUS_RTU_CLIENT_STOP_TWO ? UART_STOP_BITS_2 : UART_STOP_BITS_1, 512, 512, invert_rts);
    if (err != ESP_OK) {
        free(client);
        return extra_error(call, err);
    }
    modbus_link_init(&client->link, &rtu_ops, true);
    client->port = port;
    client->turnaround = turnaround;
    /* 3.5 characters, and the fixed 1750 us the specification sets above 19200 baud. */
    int64_t character = 1 + bits + (parity != DGX_TCL_MODBUS_RTU_CLIENT_PARITY_NONE) + (stop == DGX_TCL_MODBUS_RTU_CLIENT_STOP_TWO ? 2 : 1);
    client->gap = baud > 19200 ? 1750 : (int32_t)((character * 3500000 + baud - 1) / baud);
    int64_t delivery = (character * (RX_FULL_THRESHOLD + RX_TIMEOUT_CHARACTERS + 2) * 1000000 + baud - 1) / baud;
    client->silence = (int32_t)(delivery + 2000 > client->gap ? delivery + 2000 : client->gap);
    err = uart_set_rx_full_threshold(port, RX_FULL_THRESHOLD);
    if (err == ESP_OK) err = uart_set_rx_timeout(port, RX_TIMEOUT_CHARACTERS);
    if (err != ESP_OK) {
        uart_driver_delete(port);
        free(client);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, client);
}

#define LINK(self) ((self) ? &(self)->link : NULL)

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_read_coils(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_read_bits(call, &self->link, 1, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_read_discrete_inputs(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_read_bits(call, &self->link, 2, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_read_holding_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_read_registers(call, &self->link, 3, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_read_input_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_read_registers(call, &self->link, 4, unit, address, count, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_write_coil(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, bool value, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_write_coil(call, &self->link, unit, address, value, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_write_register(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, int32_t value, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_write_register(call, &self->link, unit, address, value, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_write_coils(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, dgx_tcl_list_t values, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_write_coils(call, &self->link, unit, address, values, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_write_registers(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t address, dgx_tcl_list_t values, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_write_registers(call, &self->link, unit, address, values, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_request(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self,
    int32_t unit, int32_t function, dgx_tcl_bytes_t data, int32_t timeout)
{
    if (call->entry) return modbus_resume(call, LINK(self));
    return modbus_raw(call, &self->link, unit, function, data, timeout);
}

dgx_tcl_status_t dgx_tcl_modbus_rtu_client_modbus_rtu_client_busy(dgx_tcl_call_t *call, dgx_tcl_modbus_rtu_client_t *self)
{
    return dgx_tcl_return_bool(call, self->link.busy);
}

dgx_tcl_status_t dgx_tcl_extra_modbus_rtu_client_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_modbus_rtu_client_commands, NULL);
}
