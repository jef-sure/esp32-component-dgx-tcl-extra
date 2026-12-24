#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "driver/spi_master.h"
#include "unconnected.h"

enum { DEVICES = 6, CLOCK_HZ = 80000000, DMA_BITS = 1 << 24 }; /* the most a chip has */

struct spi_linux_device {
    spi_host_device_t host;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    bool used;
    int max_transfer;
    unsigned devices;
} hosts[SOC_SPI_PERIPH_NUM];

esp_err_t spi_bus_initialize(spi_host_device_t host, const spi_bus_config_t *config, spi_dma_chan_t dma)
{
    if ((unsigned)host >= SOC_SPI_PERIPH_NUM) return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    const bool free = !hosts[host].used;
    if (free) {
        hosts[host].used = true;
        hosts[host].max_transfer = config->max_transfer_sz;
    }
    pthread_mutex_unlock(&lock);
    if (!free) return ESP_ERR_INVALID_STATE;
    UNCONNECTED("the SPI bus %d is connected to nothing and receives zeros", host + 1);
    return ESP_OK;
}

esp_err_t spi_bus_free(spi_host_device_t host)
{
    pthread_mutex_lock(&lock);
    const bool idle = hosts[host].used && !hosts[host].devices;
    if (idle) hosts[host].used = false;
    pthread_mutex_unlock(&lock);
    return idle ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t spi_bus_add_device(spi_host_device_t host, const spi_device_interface_config_t *config, spi_device_handle_t *device)
{
    if (config->clock_speed_hz <= 0 || config->clock_speed_hz > CLOCK_HZ) return ESP_ERR_INVALID_ARG;
    struct spi_linux_device *added = malloc(sizeof *added);
    if (!added) return ESP_ERR_NO_MEM;
    added->host = host;
    pthread_mutex_lock(&lock);
    const bool room = hosts[host].devices < DEVICES;
    if (room) ++hosts[host].devices;
    pthread_mutex_unlock(&lock);
    if (!room) {
        free(added);
        return ESP_ERR_NO_MEM;
    }
    *device = added;
    return ESP_OK;
}

esp_err_t spi_bus_remove_device(spi_device_handle_t device)
{
    pthread_mutex_lock(&lock);
    --hosts[device->host].devices;
    pthread_mutex_unlock(&lock);
    free(device);
    return ESP_OK;
}

esp_err_t spi_device_transmit(spi_device_handle_t device, spi_transaction_t *transaction)
{
    if (transaction->length > (size_t)hosts[device->host].max_transfer * 8 || transaction->length > DMA_BITS ||
        transaction->rxlength > transaction->length) return ESP_ERR_INVALID_ARG;
    if (transaction->rx_buffer) memset(transaction->rx_buffer, 0, (transaction->rxlength + 7) / 8);
    return ESP_OK;
}
