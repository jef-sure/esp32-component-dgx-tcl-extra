#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include "extra_priv.h"

/* Protocol data unit limits of the Modbus application protocol. */
#define MODBUS_PDU_MAX 253

typedef struct modbus_link modbus_link_t;
typedef struct modbus_request modbus_request_t;

/* A transport advances one request each time the waiting script resumes.
 * step returns ESP_ERR_NOT_FINISHED while the request is in progress, and
 * ESP_OK with the response PDU stored in the request. abort is called when
 * the request times out or the script is cancelled. */
typedef struct {
    esp_err_t (*step)(modbus_link_t *link, modbus_request_t *request);
    void (*abort)(modbus_link_t *link, modbus_request_t *request);
    void (*release)(modbus_link_t *link);
} modbus_ops_t;

struct modbus_link {
    const modbus_ops_t *ops;
    atomic_uint refs;
    bool busy;
    /* Serial lines address units 1-247 and broadcast writes to unit 0. */
    bool serial;
};

struct modbus_request {
    modbus_link_t *link;
    /* The timeout runs from the start of transmission, which the transport
     * marks with modbus_request_sending(); until then deadline is unset. */
    int64_t deadline;
    int32_t timeout;
    uint8_t unit;
    uint8_t function;
    uint16_t address;
    uint16_t count;
    bool raw;
    bool broadcast;
    /* The whole answer is in and the transport only waits for the silence
     * that ends it; the timeout of the request no longer applies. */
    bool ending;
    /* Transport state */
    int phase;
    int64_t mark;
    size_t sent;
    size_t received;
    size_t request_size;
    size_t response_size;
    uint8_t pdu[MODBUS_PDU_MAX];
    uint8_t response[MODBUS_PDU_MAX];
    uint8_t frame[MODBUS_PDU_MAX + 7];
};

static inline void modbus_request_sending(modbus_request_t *request, int64_t now)
{
    request->deadline = request->timeout < 0 ? INT64_MAX : now + (int64_t)request->timeout * 1000;
}

void modbus_link_init(modbus_link_t *link, const modbus_ops_t *ops, bool serial);
void modbus_link_release(modbus_link_t *link);

/* Length of the response PDU expected for the request, judged from the
 * bytes received so far: 0 while the length is not known yet, -1 when the
 * length cannot be told from the function (a raw request). */
int modbus_response_size(const modbus_request_t *request, const uint8_t *pdu, size_t received);

/* Request builders. Each validates its arguments and starts the request. */
dgx_tcl_status_t modbus_read_bits(dgx_tcl_call_t *call, modbus_link_t *link, uint8_t function,
    int32_t unit, int32_t address, int32_t count, int32_t timeout);
dgx_tcl_status_t modbus_read_registers(dgx_tcl_call_t *call, modbus_link_t *link, uint8_t function,
    int32_t unit, int32_t address, int32_t count, int32_t timeout);
dgx_tcl_status_t modbus_write_coil(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    bool value, int32_t timeout);
dgx_tcl_status_t modbus_write_register(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    int32_t value, int32_t timeout);
dgx_tcl_status_t modbus_write_coils(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    dgx_tcl_list_t values, int32_t timeout);
dgx_tcl_status_t modbus_write_registers(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    dgx_tcl_list_t values, int32_t timeout);
dgx_tcl_status_t modbus_raw(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t function,
    dgx_tcl_bytes_t data, int32_t timeout);

/* Later entries of a waiting request; link is NULL after the object was destroyed. */
dgx_tcl_status_t modbus_resume(dgx_tcl_call_t *call, modbus_link_t *link);
