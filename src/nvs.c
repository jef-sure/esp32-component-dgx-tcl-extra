#include <stdlib.h>
#include <string.h>

#include "nvs.h"
#include "nvs_flash.h"
#include "extra_nvs_tcl.h"

struct dgx_tcl_nvs {
    nvs_handle_t handle;
};

/* The IDF APIs take C strings for names and text values. Reject an embedded
 * NUL before calling them; a Tcl byte value belongs in a blob. */
static bool cstring(dgx_tcl_str_t text)
{
    return !memchr(text.text, '\0', text.len);
}

/* A typed NVS lookup can report NOT_FOUND for an existing key of another
 * type. Check the key before treating that result as a missing value. */
static esp_err_t read_error(dgx_tcl_nvs_t *storage, const char *key, nvs_type_t expected, esp_err_t err)
{
    if (err != ESP_ERR_NVS_NOT_FOUND) return err;
    nvs_type_t actual;
    esp_err_t found = nvs_find_key(storage->handle, key, &actual);
    if (found == ESP_OK) return actual == expected ? err : ESP_ERR_NVS_TYPE_MISMATCH;
    return found;
}

void dgx_tcl_nvs_free(dgx_tcl_nvs_t *storage)
{
    nvs_close(storage->handle);
    free(storage);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_new(dgx_tcl_call_t *call, dgx_tcl_str_t name, bool readonly)
{
    if (!name.len || !cstring(name)) return extra_error(call, ESP_ERR_INVALID_ARG);
    /* Initialization of an already initialized partition is harmless.
     * Leave an invalid or full partition for the application to recover. */
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) return extra_error(call, err);
    dgx_tcl_nvs_t *storage = calloc(1, sizeof *storage);
    if (!storage) return extra_error(call, ESP_ERR_NO_MEM);
    err = nvs_open(name.text, readonly ? NVS_READONLY : NVS_READWRITE, &storage->handle);
    if (err != ESP_OK) {
        free(storage);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, storage);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_get_int(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, int32_t fallback)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    int32_t value;
    esp_err_t err = nvs_get_i32(self->handle, key.text, &value);
    err = read_error(self, key.text, NVS_TYPE_I32, err);
    if (err == ESP_ERR_NVS_NOT_FOUND) return dgx_tcl_return_int(call, fallback);
    return err == ESP_OK ? dgx_tcl_return_int(call, value) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_get_string(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, dgx_tcl_str_t fallback)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    size_t size = 0;
    esp_err_t err = nvs_get_str(self->handle, key.text, NULL, &size);
    err = read_error(self, key.text, NVS_TYPE_STR, err);
    if (err == ESP_ERR_NVS_NOT_FOUND) return dgx_tcl_return_str(call, fallback.text, fallback.len);
    if (err != ESP_OK) return extra_error(call, err);
    char *value = malloc(size);
    if (!value) return extra_error(call, ESP_ERR_NO_MEM);
    err = nvs_get_str(self->handle, key.text, value, &size);
    dgx_tcl_status_t status = err == ESP_OK ? dgx_tcl_return_str(call, value, size - 1) : extra_error(call, err);
    free(value);
    return status;
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_get_bytes(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, dgx_tcl_bytes_t fallback)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    size_t size = 0;
    esp_err_t err = nvs_get_blob(self->handle, key.text, NULL, &size);
    err = read_error(self, key.text, NVS_TYPE_BLOB, err);
    if (err == ESP_ERR_NVS_NOT_FOUND) return dgx_tcl_return_bytes(call, fallback.data, fallback.len);
    if (err != ESP_OK) return extra_error(call, err);
    if (!size) return dgx_tcl_return_bytes(call, NULL, 0);
    uint8_t *value = malloc(size);
    if (!value) return extra_error(call, ESP_ERR_NO_MEM);
    err = nvs_get_blob(self->handle, key.text, value, &size);
    dgx_tcl_status_t status = err == ESP_OK ? dgx_tcl_return_bytes(call, value, size) : extra_error(call, err);
    free(value);
    return status;
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_set_int(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, int32_t value)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = nvs_set_i32(self->handle, key.text, value);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_set_string(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, dgx_tcl_str_t value)
{
    if (!cstring(key) || !cstring(value)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = nvs_set_str(self->handle, key.text, value.text);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_set_bytes(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key, dgx_tcl_bytes_t value)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = nvs_set_blob(self->handle, key.text, value.data, value.len);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_erase(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self, dgx_tcl_str_t key)
{
    if (!cstring(key)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = nvs_erase_key(self->handle, key.text);
    return err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_nvs_nvs_commit(dgx_tcl_call_t *call, dgx_tcl_nvs_t *self)
{
    esp_err_t err = nvs_commit(self->handle);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_nvs_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_nvs_commands, NULL);
}
