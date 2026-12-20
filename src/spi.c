#include <stdatomic.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "soc/soc_caps.h"
#include "extra_spi_tcl.h"
#include "io.h"

struct dgx_tcl_spi_bus {
    spi_host_device_t host;
    int32_t max_transfer;
    extra_io_worker_t *worker;
    atomic_uint refs;
};

struct dgx_tcl_spi_device {
    spi_device_handle_t handle;
    dgx_tcl_spi_bus_t *bus;
    atomic_uint refs;
};

static void bus_retain(dgx_tcl_spi_bus_t *bus) { atomic_fetch_add(&bus->refs, 1); }
static void device_retain(dgx_tcl_spi_device_t *device) { atomic_fetch_add(&device->refs, 1); }

void dgx_tcl_spi_bus_free(dgx_tcl_spi_bus_t *bus)
{
    if (atomic_fetch_sub(&bus->refs, 1) != 1) return;
    spi_bus_free(bus->host);
    extra_io_release(bus->worker);
    free(bus);
}

void dgx_tcl_spi_device_free(dgx_tcl_spi_device_t *device)
{
    if (atomic_fetch_sub(&device->refs, 1) != 1) return;
    spi_bus_remove_device(device->handle);
    dgx_tcl_spi_bus_free(device->bus);
    free(device);
}

static void release_device_job(void *object) { dgx_tcl_spi_device_free(object); }

static bool output_pin(int32_t pin)
{
    return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

dgx_tcl_status_t dgx_tcl_spi_spi_bus_new(dgx_tcl_call_t *call, int32_t host, int32_t mosi, int32_t miso, int32_t sclk, int32_t max_transfer)
{
    if (host < 2 || host > SOC_SPI_PERIPH_NUM || !output_pin(sclk) || (mosi != -1 && !output_pin(mosi)) ||
        (miso != -1 && (miso < 0 || miso >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(miso))) || (mosi == -1 && miso == -1) ||
        (mosi >= 0 && mosi == miso) || sclk == mosi || sclk == miso || max_transfer <= 0 || (size_t)max_transfer > SIZE_MAX / 8)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_spi_bus_t *bus = calloc(1, sizeof *bus);
    if (!bus) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&bus->refs, 1);
    bus->host = (spi_host_device_t)(host - 1);
    bus->max_transfer = max_transfer;
    const spi_bus_config_t config = {
        .mosi_io_num = mosi, .miso_io_num = miso, .sclk_io_num = sclk, .quadwp_io_num = -1, .quadhd_io_num = -1,
        .data4_io_num = -1, .data5_io_num = -1, .data6_io_num = -1, .data7_io_num = -1,
        .max_transfer_sz = max_transfer,
    };
    esp_err_t err = spi_bus_initialize(bus->host, &config, SPI_DMA_CH_AUTO);
    if (err == ESP_OK) {
        bus->worker = extra_io_acquire();
        if (!bus->worker) {
            spi_bus_free(bus->host);
            err = ESP_ERR_NO_MEM;
        }
    }
    if (err != ESP_OK) {
        free(bus);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, bus);
}

dgx_tcl_status_t dgx_tcl_spi_spi_device_new(dgx_tcl_call_t *call, dgx_tcl_spi_bus_t *bus, int32_t cs, int32_t frequency, int32_t mode)
{
    if (!bus || (cs != -1 && !output_pin(cs)) || frequency <= 0 || mode < 0 || mode > 3)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_spi_device_t *device = calloc(1, sizeof *device);
    if (!device) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&device->refs, 1);
    const spi_device_interface_config_t config = {
        .clock_speed_hz = frequency, .spics_io_num = cs, .mode = mode, .queue_size = 1,
    };
    esp_err_t err = spi_bus_add_device(bus->host, &config, &device->handle);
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
    dgx_tcl_spi_device_t *device = job->object;
    spi_transaction_t transaction = {
        .length = job->input_size * 8,
        .rxlength = job->output_size * 8,
        .tx_buffer = job->data,
        .rx_buffer = job->output_size ? extra_io_output(job) : NULL,
    };
    return spi_device_transmit(device->handle, &transaction);
}

static dgx_tcl_status_t start_transfer(dgx_tcl_call_t *call, dgx_tcl_spi_device_t *self, const uint8_t *input, size_t count, bool receive)
{
    if (call->entry) return extra_io_resume(call);
    if (count > (size_t)self->bus->max_transfer) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!count) return receive ? dgx_tcl_return_bytes(call, NULL, 0) : DGX_TCL_OK;
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("SPI transactions require a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(input, count, receive ? count : 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = transfer;
    job->release = release_device_job;
    job->object = self;
    device_retain(self);
    return extra_io_submit(call, self->bus->worker, job);
}

dgx_tcl_status_t dgx_tcl_spi_spi_device_read(dgx_tcl_call_t *call, dgx_tcl_spi_device_t *self, int32_t count)
{
    if (call->entry) return extra_io_resume(call);
    if (count < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    return start_transfer(call, self, NULL, count, true);
}

dgx_tcl_status_t dgx_tcl_spi_spi_device_write(dgx_tcl_call_t *call, dgx_tcl_spi_device_t *self, dgx_tcl_bytes_t data)
{
    return start_transfer(call, self, data.data, data.len, false);
}

dgx_tcl_status_t dgx_tcl_spi_spi_device_transfer(dgx_tcl_call_t *call, dgx_tcl_spi_device_t *self, dgx_tcl_bytes_t data)
{
    return start_transfer(call, self, data.data, data.len, true);
}

dgx_tcl_status_t dgx_tcl_extra_spi_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_spi_commands, NULL);
}
