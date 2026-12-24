#include <pthread.h>
#include <stdlib.h>

#include "driver/i2c_master.h"
#include "unconnected.h"

struct i2c_linux_bus {
    bool used;
    unsigned devices;
};

struct i2c_linux_device {
    i2c_master_bus_handle_t bus;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct i2c_linux_bus buses[I2C_NUM_MAX];

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *config, i2c_master_bus_handle_t *bus)
{
    int port = config->i2c_port;
    if (port < -1 || port >= I2C_NUM_MAX) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    pthread_mutex_lock(&lock);
    if (port < 0) {
        port = 0;
        while (port < I2C_NUM_MAX && buses[port].used) ++port;
        if (port == I2C_NUM_MAX) err = ESP_ERR_NOT_FOUND;
    } else if (buses[port].used) err = ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        buses[port] = (struct i2c_linux_bus){.used = true};
        *bus = &buses[port];
    }
    pthread_mutex_unlock(&lock);
    if (err == ESP_OK) UNCONNECTED("the I2C bus on GPIO %d and %d has no devices", config->sda_io_num, config->scl_io_num);
    return err;
}

esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus)
{
    pthread_mutex_lock(&lock);
    const bool idle = !bus->devices;
    if (idle) bus->used = false;
    pthread_mutex_unlock(&lock);
    return idle ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *config, i2c_master_dev_handle_t *device)
{
    if (!config->scl_speed_hz) return ESP_ERR_INVALID_ARG;
    struct i2c_linux_device *added = malloc(sizeof *added);
    if (!added) return ESP_ERR_NO_MEM;
    added->bus = bus;
    pthread_mutex_lock(&lock);
    ++bus->devices;
    pthread_mutex_unlock(&lock);
    *device = added;
    return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t device)
{
    pthread_mutex_lock(&lock);
    --device->bus->devices;
    pthread_mutex_unlock(&lock);
    free(device);
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int timeout_ms)
{
    return ESP_ERR_NOT_FOUND;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t device, const uint8_t *data, size_t size, int timeout_ms)
{
    return ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t device, uint8_t *data, size_t size, int timeout_ms)
{
    return ESP_ERR_INVALID_STATE;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const uint8_t *data, size_t size, uint8_t *answer,
    size_t answer_size, int timeout_ms)
{
    return ESP_ERR_INVALID_STATE;
}
