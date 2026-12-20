#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "extra_buffer_tcl.h"

struct dgx_tcl_buffer {
    uint8_t *data;
    int32_t size;
};

void dgx_tcl_buffer_free(dgx_tcl_buffer_t *buffer)
{
    heap_caps_free(buffer->data);
    free(buffer);
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_new(dgx_tcl_call_t *call, int32_t size, dgx_tcl_buffer_memory_t memory)
{
    if (size <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_buffer_t *buffer = calloc(1, sizeof *buffer);
    if (!buffer) return extra_error(call, ESP_ERR_NO_MEM);
    uint32_t caps = MALLOC_CAP_8BIT | (memory == DGX_TCL_BUFFER_MEMORY_PSRAM ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL);
    buffer->data = heap_caps_calloc(1, size, caps);
    if (!buffer->data) {
        free(buffer);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    buffer->size = size;
    return dgx_tcl_return_instance(call, buffer);
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_size(dgx_tcl_call_t *call, dgx_tcl_buffer_t *self)
{
    return dgx_tcl_return_int(call, self->size);
}

/* Validate before adding or converting offsets to pointers. */
static bool span(dgx_tcl_buffer_t *buffer, int32_t offset, size_t count)
{
    return offset >= 0 && offset <= buffer->size && count <= (size_t)(buffer->size - offset);
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_read(dgx_tcl_call_t *call, dgx_tcl_buffer_t *self, int32_t offset, int32_t count)
{
    if (count < 0 || !span(self, offset, count)) return extra_error(call, ESP_ERR_INVALID_ARG);
    return dgx_tcl_return_bytes(call, self->data + offset, count);
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_write(dgx_tcl_call_t *call, dgx_tcl_buffer_t *self, int32_t offset, dgx_tcl_bytes_t data)
{
    if (!span(self, offset, data.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (data.len) memcpy(self->data + offset, data.data, data.len);
    return DGX_TCL_OK;
}

static bool remaining(dgx_tcl_buffer_t *buffer, int32_t offset, int32_t *count)
{
    if (!span(buffer, offset, 0) || *count < -1) return false;
    if (*count == -1) *count = buffer->size - offset;
    return span(buffer, offset, *count);
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_fill(dgx_tcl_call_t *call, dgx_tcl_buffer_t *self, dgx_tcl_bytes_t data, int32_t offset, int32_t count)
{
    if (!remaining(self, offset, &count) || (!data.len && count)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!count) return DGX_TCL_OK;
    uint8_t *out = self->data + offset;
    if (data.len == 1) {
        memset(out, data.data[0], count);
    } else {
        size_t written = data.len < (size_t)count ? data.len : (size_t)count;
        memcpy(out, data.data, written);
        /* Double the initialized part on each pass. The last pass can be
         * shorter than the repeated pattern. */
        while (written < (size_t)count) {
            size_t left = (size_t)count - written;
            size_t chunk = written < left ? written : left;
            memcpy(out + written, out, chunk);
            written += chunk;
        }
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_buffer_buffer_sum(dgx_tcl_call_t *call, dgx_tcl_buffer_t *self, int32_t offset, int32_t count)
{
    if (!remaining(self, offset, &count)) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint32_t sum = 0;
    const uint8_t *data = self->data + offset;
    for (int32_t i = 0; i < count; ++i) sum += data[i];
    return dgx_tcl_return_int(call, (int32_t)sum);
}

dgx_tcl_status_t dgx_tcl_extra_buffer_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_buffer_commands, NULL);
}
