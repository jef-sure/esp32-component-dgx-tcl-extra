#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "modbus_priv.h"

enum {
    READ_COILS = 1,
    READ_DISCRETE_INPUTS = 2,
    READ_HOLDING_REGISTERS = 3,
    READ_INPUT_REGISTERS = 4,
    WRITE_SINGLE_COIL = 5,
    WRITE_SINGLE_REGISTER = 6,
    WRITE_MULTIPLE_COILS = 15,
    WRITE_MULTIPLE_REGISTERS = 16,
};

void modbus_link_init(modbus_link_t *link, const modbus_ops_t *ops, bool serial)
{
    link->ops = ops;
    atomic_init(&link->refs, 1);
    link->busy = false;
    link->serial = serial;
}

void modbus_link_release(modbus_link_t *link)
{
    if (atomic_fetch_sub(&link->refs, 1) == 1) link->ops->release(link);
}

int modbus_response_size(const modbus_request_t *request, const uint8_t *pdu, size_t received)
{
    if (received < 1) return 0;
    if (pdu[0] & 0x80) return 2;
    switch (pdu[0]) {
    case READ_COILS:
    case READ_DISCRETE_INPUTS:
    case READ_HOLDING_REGISTERS:
    case READ_INPUT_REGISTERS:
        return received < 2 ? 0 : 2 + pdu[1];
    case WRITE_SINGLE_COIL:
    case WRITE_SINGLE_REGISTER:
    case WRITE_MULTIPLE_COILS:
    case WRITE_MULTIPLE_REGISTERS:
        return 5;
    default:
        return -1;
    }
}

static uint16_t be16(const uint8_t *bytes) {return (uint16_t)(bytes[0] << 8 | bytes[1]);}

static void put16(uint8_t *bytes, unsigned value)
{
    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)value;
}

static const char *exception_name(unsigned code)
{
    switch (code) {
    case 1: return "ILLEGAL_FUNCTION";
    case 2: return "ILLEGAL_DATA_ADDRESS";
    case 3: return "ILLEGAL_DATA_VALUE";
    case 4: return "SERVER_DEVICE_FAILURE";
    case 5: return "ACKNOWLEDGE";
    case 6: return "SERVER_DEVICE_BUSY";
    case 8: return "MEMORY_PARITY_ERROR";
    case 10: return "GATEWAY_PATH_UNAVAILABLE";
    case 11: return "GATEWAY_TARGET_DEVICE_FAILED_TO_RESPOND";
    default: return "EXCEPTION";
    }
}

static void finish(dgx_tcl_call_t *call)
{
    modbus_request_t *request = (modbus_request_t *)call->state;
    if (!request) return;
    modbus_link_t *link = request->link;
    link->busy = false;
    free(request);
    call->state = 0;
    modbus_link_release(link);
}

static dgx_tcl_status_t fail(dgx_tcl_call_t *call, esp_err_t err)
{
    finish(call);
    return extra_error(call, err);
}

/* Turns a complete response PDU into the result of the command. */
static dgx_tcl_status_t result(dgx_tcl_call_t *call, const modbus_request_t *request)
{
    const uint8_t *pdu = request->response;
    size_t size = request->response_size;
    if (request->broadcast) return DGX_TCL_OK;
    if (size < 1 || (pdu[0] & 0x7f) != request->function) return extra_error(call, ESP_ERR_INVALID_RESPONSE);
    if (pdu[0] & 0x80) {
        if (size != 2) return extra_error(call, ESP_ERR_INVALID_RESPONSE);
        char message[64];
        snprintf(message, sizeof message, "Modbus exception %u", pdu[1]);
        return dgx_tcl_error_code(call, message, "MODBUS", exception_name(pdu[1]), pdu[1]);
    }
    if (request->raw) return dgx_tcl_return_bytes(call, pdu + 1, size - 1);
    switch (request->function) {
    case READ_COILS:
    case READ_DISCRETE_INPUTS:
        if (size != 2u + (request->count + 7u) / 8u || pdu[1] != (request->count + 7u) / 8u)
            return extra_error(call, ESP_ERR_INVALID_RESPONSE);
        for (unsigned i = 0; i < request->count; ++i)
            if (dgx_tcl_append_int(call, pdu[2 + i / 8] >> (i % 8) & 1) != DGX_TCL_OK) return DGX_TCL_ERROR;
        return DGX_TCL_OK;
    case READ_HOLDING_REGISTERS:
    case READ_INPUT_REGISTERS:
        if (size != 2u + 2u * request->count || pdu[1] != 2u * request->count) return extra_error(call, ESP_ERR_INVALID_RESPONSE);
        for (unsigned i = 0; i < request->count; ++i)
            if (dgx_tcl_append_int(call, be16(pdu + 2 + 2 * i)) != DGX_TCL_OK) return DGX_TCL_ERROR;
        return DGX_TCL_OK;
    case WRITE_SINGLE_COIL:
    case WRITE_SINGLE_REGISTER:
        /* The server echoes the request. */
        if (size != 5 || memcmp(pdu, request->pdu, 5)) return extra_error(call, ESP_ERR_INVALID_RESPONSE);
        return DGX_TCL_OK;
    default:
        /* Multiple writes return the address and the quantity. */
        if (size != 5 || memcmp(pdu, request->pdu, 5)) return extra_error(call, ESP_ERR_INVALID_RESPONSE);
        return DGX_TCL_OK;
    }
}

static dgx_tcl_status_t step(dgx_tcl_call_t *call)
{
    modbus_request_t *request = (modbus_request_t *)call->state;
    modbus_link_t *link = request->link;
    esp_err_t err = link->ops->step(link, request);
    if (err == ESP_ERR_NOT_FINISHED) {
        if (esp_timer_get_time() < request->deadline) return dgx_tcl_wait_ms(call, 1);
        link->ops->abort(link, request);
        return fail(call, ESP_ERR_TIMEOUT);
    }
    if (err != ESP_OK) {
        link->ops->abort(link, request);
        return fail(call, err);
    }
    dgx_tcl_status_t status = result(call, request);
    finish(call);
    return status;
}

dgx_tcl_status_t modbus_resume(dgx_tcl_call_t *call, modbus_link_t *link)
{
    modbus_request_t *request = (modbus_request_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !link) {
        if (request) request->link->ops->abort(request->link, request);
        finish(call);
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    return step(call);
}

static modbus_request_t *new_request(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, uint8_t function,
    int32_t timeout, bool writes, esp_err_t *err)
{
    bool broadcast = link->serial && unit == 0;
    if (unit < 0 || unit > (link->serial ? 247 : 255) || (broadcast && !writes) || timeout == 0 || timeout < -1) {
        *err = ESP_ERR_INVALID_ARG;
        return NULL;
    }
    if (link->busy) {
        *err = ESP_ERR_INVALID_STATE;
        return NULL;
    }
    modbus_request_t *request = calloc(1, sizeof *request);
    if (!request) {
        *err = ESP_ERR_NO_MEM;
        return NULL;
    }
    request->link = link;
    request->unit = (uint8_t)unit;
    request->function = function;
    request->broadcast = broadcast;
    request->deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
    request->pdu[0] = function;
    return request;
}

static dgx_tcl_status_t start(dgx_tcl_call_t *call, modbus_request_t *request)
{
    if (call->tcl->lights) {
        free(request);
        return dgx_tcl_error(call, DGX_TCL_LIT("Modbus requests require a script that can wait"));
    }
    modbus_link_t *link = request->link;
    link->busy = true;
    atomic_fetch_add(&link->refs, 1);
    call->state = (uintptr_t)request;
    return step(call);
}

static bool valid_range(int32_t address, int32_t count, int32_t limit)
{
    return address >= 0 && address <= 0xffff && count >= 1 && count <= limit && address + count <= 0x10000;
}

dgx_tcl_status_t modbus_read_bits(dgx_tcl_call_t *call, modbus_link_t *link, uint8_t function,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (!valid_range(address, count, 2000)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, function, timeout, false, &err);
    if (!request) return extra_error(call, err);
    request->address = (uint16_t)address;
    request->count = (uint16_t)count;
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, (unsigned)count);
    request->request_size = 5;
    return start(call, request);
}

dgx_tcl_status_t modbus_read_registers(dgx_tcl_call_t *call, modbus_link_t *link, uint8_t function,
    int32_t unit, int32_t address, int32_t count, int32_t timeout)
{
    if (!valid_range(address, count, 125)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, function, timeout, false, &err);
    if (!request) return extra_error(call, err);
    request->address = (uint16_t)address;
    request->count = (uint16_t)count;
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, (unsigned)count);
    request->request_size = 5;
    return start(call, request);
}

dgx_tcl_status_t modbus_write_coil(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    bool value, int32_t timeout)
{
    if (!valid_range(address, 1, 1)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, WRITE_SINGLE_COIL, timeout, true, &err);
    if (!request) return extra_error(call, err);
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, value ? 0xff00 : 0);
    request->request_size = 5;
    return start(call, request);
}

dgx_tcl_status_t modbus_write_register(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    int32_t value, int32_t timeout)
{
    if (!valid_range(address, 1, 1) || value < -32768 || value > 0xffff) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, WRITE_SINGLE_REGISTER, timeout, true, &err);
    if (!request) return extra_error(call, err);
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, (unsigned)value & 0xffff);
    request->request_size = 5;
    return start(call, request);
}

dgx_tcl_status_t modbus_write_coils(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    dgx_tcl_list_t values, int32_t timeout)
{
    size_t count = dgx_tcl_list_count(values);
    if (count > 1968 || !valid_range(address, (int32_t)count, 1968)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, WRITE_MULTIPLE_COILS, timeout, true, &err);
    if (!request) return extra_error(call, err);
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, (unsigned)count);
    request->pdu[5] = (uint8_t)((count + 7) / 8);
    for (size_t i = 0; i < count; ++i) {
        bool bit;
        if (dgx_tcl_list_bool(call, values, i, &bit) != DGX_TCL_OK) {
            free(request);
            return DGX_TCL_ERROR;
        }
        if (bit) request->pdu[6 + i / 8] |= (uint8_t)(1u << (i % 8));
    }
    request->request_size = 6 + request->pdu[5];
    return start(call, request);
}

dgx_tcl_status_t modbus_write_registers(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t address,
    dgx_tcl_list_t values, int32_t timeout)
{
    size_t count = dgx_tcl_list_count(values);
    if (count > 123 || !valid_range(address, (int32_t)count, 123)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, WRITE_MULTIPLE_REGISTERS, timeout, true, &err);
    if (!request) return extra_error(call, err);
    put16(request->pdu + 1, (unsigned)address);
    put16(request->pdu + 3, (unsigned)count);
    request->pdu[5] = (uint8_t)(2 * count);
    for (size_t i = 0; i < count; ++i) {
        int32_t value;
        if (dgx_tcl_list_int(call, values, i, &value) != DGX_TCL_OK) {
            free(request);
            return DGX_TCL_ERROR;
        }
        if (value < -32768 || value > 0xffff) {
            free(request);
            return extra_error(call, ESP_ERR_INVALID_ARG);
        }
        put16(request->pdu + 6 + 2 * i, (unsigned)value & 0xffff);
    }
    request->request_size = 6 + 2 * count;
    return start(call, request);
}

dgx_tcl_status_t modbus_raw(dgx_tcl_call_t *call, modbus_link_t *link, int32_t unit, int32_t function,
    dgx_tcl_bytes_t data, int32_t timeout)
{
    if (function < 1 || function > 127 || data.len > MODBUS_PDU_MAX - 1) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err;
    modbus_request_t *request = new_request(call, link, unit, (uint8_t)function, timeout, true, &err);
    if (!request) return extra_error(call, err);
    request->raw = true;
    if (data.len) memcpy(request->pdu + 1, data.data, data.len);
    request->request_size = 1 + data.len;
    return start(call, request);
}
