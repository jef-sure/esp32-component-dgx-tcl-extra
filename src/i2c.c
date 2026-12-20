#include <stdatomic.h>
#include <pthread.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "extra_i2c_tcl.h"
#include "io.h"

struct dgx_tcl_i2c_bus {
    i2c_master_bus_handle_t handle;
    extra_io_worker_t *worker;
    atomic_uint refs;
    pthread_mutex_t lock;
};

struct dgx_tcl_i2c_device {
    extra_io_work_t close_work;
    i2c_master_dev_handle_t handle;
    dgx_tcl_i2c_bus_t *bus;
    atomic_uint refs;
};

static void bus_retain(dgx_tcl_i2c_bus_t *bus) { atomic_fetch_add(&bus->refs, 1); }
static void device_retain(dgx_tcl_i2c_device_t *device) { atomic_fetch_add(&device->refs, 1); }

void dgx_tcl_i2c_bus_free(dgx_tcl_i2c_bus_t *bus)
{
    if (atomic_fetch_sub(&bus->refs, 1) != 1) return;
    esp_err_t err = i2c_del_master_bus(bus->handle);
    if (err != ESP_OK) ESP_LOGE("tcl_i2c", "delete bus: %s", esp_err_to_name(err));
    pthread_mutex_destroy(&bus->lock);
    extra_io_release(bus->worker);
    free(bus);
}

/* IDF cannot remove a device while a transaction of another device on
 * the same bus is running. Serialize removal with the transfers. */
static void close_device(dgx_tcl_i2c_device_t *device)
{
    esp_err_t err = i2c_master_bus_rm_device(device->handle);
    pthread_mutex_unlock(&device->bus->lock);
    if (err != ESP_OK) ESP_LOGE("tcl_i2c", "remove device: %s", esp_err_to_name(err));
    dgx_tcl_i2c_bus_free(device->bus);
    free(device);
}

static void close_on_worker(extra_io_work_t *work)
{
    dgx_tcl_i2c_device_t *device = (dgx_tcl_i2c_device_t *)work;
    pthread_mutex_lock(&device->bus->lock);
    close_device(device);
}

void dgx_tcl_i2c_device_free(dgx_tcl_i2c_device_t *device)
{
    if (atomic_fetch_sub(&device->refs, 1) != 1) return;
    if (pthread_mutex_trylock(&device->bus->lock) == 0) {
        close_device(device);
    } else {
        device->close_work.run = close_on_worker;
        extra_io_enqueue(device->bus->worker, &device->close_work);
    }
}

static void release_bus_job(void *object) { dgx_tcl_i2c_bus_free(object); }
static void release_device_job(void *object) { dgx_tcl_i2c_device_free(object); }

dgx_tcl_status_t dgx_tcl_i2c_i2c_bus_new(dgx_tcl_call_t *call, int32_t sda, int32_t scl, int32_t port, bool pullup)
{
    if (sda < 0 || sda >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(sda) ||
        scl < 0 || scl >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(scl) || sda == scl ||
        port < -1 || port >= I2C_NUM_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_i2c_bus_t *bus = calloc(1, sizeof *bus);
    if (!bus) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&bus->refs, 1);
    if (pthread_mutex_init(&bus->lock, NULL) != 0) {
        free(bus);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    const i2c_master_bus_config_t config = {
        .i2c_port = port, .sda_io_num = sda, .scl_io_num = scl, .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = pullup,
    };
    esp_err_t err = i2c_new_master_bus(&config, &bus->handle);
    if (err == ESP_OK) {
        bus->worker = extra_io_acquire();
        if (!bus->worker) {
            i2c_del_master_bus(bus->handle);
            err = ESP_ERR_NO_MEM;
        }
    }
    if (err != ESP_OK) {
        pthread_mutex_destroy(&bus->lock);
        free(bus);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, bus);
}

static esp_err_t probe(extra_io_job_t *job)
{
    dgx_tcl_i2c_bus_t *bus = job->object;
    pthread_mutex_lock(&bus->lock);
    esp_err_t err = i2c_master_probe(bus->handle, job->argument, job->timeout);
    pthread_mutex_unlock(&bus->lock);
    job->value = err == ESP_OK;
    return err == ESP_ERR_NOT_FOUND ? ESP_OK : err;
}

dgx_tcl_status_t dgx_tcl_i2c_i2c_bus_probe(dgx_tcl_call_t *call, dgx_tcl_i2c_bus_t *self, int32_t address, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("I2C transactions require a script that can wait"));
    if (address < 0 || address > 0x7f || timeout < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = probe;
    job->release = release_bus_job;
    job->object = self;
    job->argument = address;
    job->timeout = timeout;
    job->returns_bool = true;
    bus_retain(self);
    return extra_io_submit(call, self->worker, job);
}

dgx_tcl_status_t dgx_tcl_i2c_i2c_device_new(dgx_tcl_call_t *call, dgx_tcl_i2c_bus_t *bus, int32_t address, int32_t frequency)
{
    if (!bus || address < 0 || address > 0x7f || frequency <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_i2c_device_t *device = calloc(1, sizeof *device);
    if (!device) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&device->refs, 1);
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = address, .scl_speed_hz = frequency,
    };
    if (pthread_mutex_trylock(&bus->lock) != 0) {
        free(device);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    esp_err_t err = i2c_master_bus_add_device(bus->handle, &config, &device->handle);
    pthread_mutex_unlock(&bus->lock);
    if (err != ESP_OK) {
        free(device);
        return extra_error(call, err);
    }
    device->bus = bus;
    bus_retain(bus);
    return dgx_tcl_return_instance(call, device);
}

static esp_err_t transfer(extra_io_job_t *job)
{
    dgx_tcl_i2c_device_t *device = job->object;
    esp_err_t err;
    pthread_mutex_lock(&device->bus->lock);
    if (job->input_size && job->output_size)
        err = i2c_master_transmit_receive(device->handle, job->data, job->input_size, extra_io_output(job), job->output_size, job->timeout);
    else if (job->input_size) err = i2c_master_transmit(device->handle, job->data, job->input_size, job->timeout);
    else err = i2c_master_receive(device->handle, extra_io_output(job), job->output_size, job->timeout);
    pthread_mutex_unlock(&device->bus->lock);
    return err;
}

static dgx_tcl_status_t start_transfer(dgx_tcl_call_t *call, dgx_tcl_i2c_device_t *self, const uint8_t *data, size_t size, int32_t count, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("I2C transactions require a script that can wait"));
    if (count < 0 || timeout < 0 || (!size && !count)) return extra_error(call, ESP_ERR_INVALID_ARG);
    extra_io_job_t *job = extra_io_job_new(data, size, count);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = transfer;
    job->release = release_device_job;
    job->object = self;
    job->timeout = timeout;
    device_retain(self);
    return extra_io_submit(call, self->bus->worker, job);
}

dgx_tcl_status_t dgx_tcl_i2c_i2c_device_read(dgx_tcl_call_t *call, dgx_tcl_i2c_device_t *self, int32_t count, int32_t timeout)
{
    return start_transfer(call, self, NULL, 0, count, timeout);
}

dgx_tcl_status_t dgx_tcl_i2c_i2c_device_write(dgx_tcl_call_t *call, dgx_tcl_i2c_device_t *self, dgx_tcl_bytes_t data, int32_t timeout)
{
    return start_transfer(call, self, data.data, data.len, 0, timeout);
}

dgx_tcl_status_t dgx_tcl_i2c_i2c_device_transfer(dgx_tcl_call_t *call, dgx_tcl_i2c_device_t *self, dgx_tcl_bytes_t data, int32_t count, int32_t timeout)
{
    return start_transfer(call, self, data.data, data.len, count, timeout);
}

dgx_tcl_status_t dgx_tcl_extra_i2c_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_i2c_commands, NULL);
}
