#include <pthread.h>

#include "driver/twai.h"
#include "unconnected.h"

enum { CONTROLLERS = 3, PASSIVE = 128 /* the errors at which a sender nobody acknowledges stays */ };

struct twai_linux {
    bool used;
    twai_mode_t mode;
    twai_state_t state;
    uint32_t queue;
    uint32_t pending;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct twai_linux controllers[CONTROLLERS];

esp_err_t twai_driver_install_v2(const twai_general_config_t *general, const twai_timing_config_t *timing,
    const twai_filter_config_t *filter, twai_handle_t *bus)
{
    if (general->controller_id < 0 || general->controller_id >= CONTROLLERS) return ESP_ERR_INVALID_ARG;
    struct twai_linux *controller = &controllers[general->controller_id];
    pthread_mutex_lock(&lock);
    const bool free = !controller->used;
    if (free) *controller = (struct twai_linux){.used = true, .mode = general->mode, .queue = general->tx_queue_len};
    pthread_mutex_unlock(&lock);
    if (!free) return ESP_ERR_INVALID_STATE;
    *bus = controller;
    UNCONNECTED("the CAN controller on GPIO %d and %d is alone on its bus", general->tx_io, general->rx_io);
    return ESP_OK;
}

esp_err_t twai_driver_uninstall_v2(twai_handle_t bus)
{
    if (bus->state != TWAI_STATE_STOPPED) return ESP_ERR_INVALID_STATE;
    bus->used = false;
    return ESP_OK;
}

esp_err_t twai_start_v2(twai_handle_t bus)
{
    if (bus->state != TWAI_STATE_STOPPED) return ESP_ERR_INVALID_STATE;
    bus->state = TWAI_STATE_RUNNING;
    return ESP_OK;
}

esp_err_t twai_stop_v2(twai_handle_t bus)
{
    if (bus->state != TWAI_STATE_RUNNING) return ESP_ERR_INVALID_STATE;
    bus->state = TWAI_STATE_STOPPED;
    bus->pending = 0;
    return ESP_OK;
}

esp_err_t twai_transmit_v2(twai_handle_t bus, const twai_message_t *message, TickType_t ticks)
{
    if (bus->mode == TWAI_MODE_LISTEN_ONLY) return ESP_ERR_NOT_SUPPORTED;
    if (bus->state != TWAI_STATE_RUNNING) return ESP_ERR_INVALID_STATE;
    if (bus->mode == TWAI_MODE_NO_ACK) return ESP_OK;
    if (bus->pending > bus->queue) return ESP_ERR_TIMEOUT; /* the one being sent and a full queue */
    ++bus->pending;
    return ESP_OK;
}

esp_err_t twai_receive_v2(twai_handle_t bus, twai_message_t *message, TickType_t ticks)
{
    return ESP_ERR_TIMEOUT;
}

esp_err_t twai_initiate_recovery_v2(twai_handle_t bus)
{
    return ESP_ERR_INVALID_STATE; /* it is never off the bus */
}

esp_err_t twai_get_status_info_v2(twai_handle_t bus, twai_status_info_t *status)
{
    *status = (twai_status_info_t){.state = bus->state, .msgs_to_tx = bus->pending, .tx_error_counter = bus->pending ? PASSIVE : 0};
    return ESP_OK;
}
