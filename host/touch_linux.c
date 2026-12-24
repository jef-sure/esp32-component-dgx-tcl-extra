#include "driver/touch_sens.h"
#include "soc/touch_sensor_periph.h"
#include "unconnected.h"

enum { UNTOUCHED = 1000 }; /* what a channel reads, always the same */

/* the handles tell nothing but that they are there */
struct touch_linux_controller {char none;};
struct touch_linux_channel {char none;};

/* 0 to 15 of the ESP32, the ESP32-S2, the ESP32-S3 and the ESP32-P4, then the rest of the ESP32 */
const int touch_sensor_channel_io_map[TOUCH_MAX_CHAN_ID + 1] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 27, 32, 33,
};

static struct touch_linux_controller only;
static struct touch_linux_channel channels[TOUCH_MAX_CHAN_ID + 1];

esp_err_t touch_sensor_new_controller(const touch_sensor_config_t *config, touch_sensor_handle_t *controller)
{
    *controller = &only;
    return ESP_OK;
}

esp_err_t touch_sensor_del_controller(touch_sensor_handle_t controller)
{
    return ESP_OK;
}

esp_err_t touch_sensor_enable(touch_sensor_handle_t controller)
{
    return ESP_OK;
}

esp_err_t touch_sensor_disable(touch_sensor_handle_t controller)
{
    return ESP_OK;
}

esp_err_t touch_sensor_start_continuous_scanning(touch_sensor_handle_t controller)
{
    return ESP_OK;
}

esp_err_t touch_sensor_stop_continuous_scanning(touch_sensor_handle_t controller)
{
    return ESP_OK;
}

esp_err_t touch_sensor_new_channel(touch_sensor_handle_t controller, int id, const touch_channel_config_t *config, touch_channel_handle_t *channel)
{
    *channel = &channels[id];
    UNCONNECTED("nobody touches GPIO %d: it always reads %d", touch_sensor_channel_io_map[id], UNTOUCHED);
    return ESP_OK;
}

esp_err_t touch_sensor_del_channel(touch_channel_handle_t channel)
{
    return ESP_OK;
}

esp_err_t touch_channel_read_data(touch_channel_handle_t channel, touch_chan_data_type_t type, uint32_t *data)
{
    data[0] = UNTOUCHED;
    return ESP_OK;
}
