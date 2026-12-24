#pragma once
/*
 * driver/touch_sens.h of ESP-IDF for its linux target, as far as this component uses it: pins that nobody touches. The
 * pins are those of all the chips with touch inputs.
 */
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The names of the ESP32-S2 and the ESP32-S3: this version asks for nothing but the channels. */
#define SOC_TOUCH_SENSOR_VERSION 2
#define TOUCH_MIN_CHAN_ID 0
#define TOUCH_MAX_CHAN_ID 18
#define TOUCH_SAMPLE_CFG_NUM 1

typedef enum { TOUCH_VOLT_LIM_L_0V5 } touch_volt_lim_l_t;
typedef enum { TOUCH_VOLT_LIM_H_2V2 } touch_volt_lim_h_t;
typedef enum { TOUCH_CHARGE_SPEED_7 } touch_charge_speed_t;
typedef enum { TOUCH_INIT_CHARGE_VOLT_DEFAULT } touch_init_charge_volt_t;
typedef enum { TOUCH_CHAN_DATA_TYPE_RAW } touch_chan_data_type_t;
typedef struct touch_linux_controller *touch_sensor_handle_t;
typedef struct touch_linux_channel *touch_channel_handle_t;

typedef struct {
    uint32_t charge_times;
    touch_volt_lim_l_t low;
    touch_volt_lim_h_t high;
} touch_sensor_sample_config_t;

typedef struct {
    uint32_t sample_cfg_num;
    touch_sensor_sample_config_t *sample_cfg;
} touch_sensor_config_t;

typedef struct {
    uint32_t active_thresh[TOUCH_SAMPLE_CFG_NUM];
    touch_charge_speed_t charge_speed;
    touch_init_charge_volt_t init_charge_volt;
} touch_channel_config_t;

#define TOUCH_SENSOR_V2_DEFAULT_SAMPLE_CONFIG(times, low_, high_) {.charge_times = (times), .low = (low_), .high = (high_)}
#define TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(count, samples) {.sample_cfg_num = (count), .sample_cfg = (samples)}

esp_err_t touch_sensor_new_controller(const touch_sensor_config_t *config, touch_sensor_handle_t *controller);
esp_err_t touch_sensor_del_controller(touch_sensor_handle_t controller);
esp_err_t touch_sensor_enable(touch_sensor_handle_t controller);
esp_err_t touch_sensor_disable(touch_sensor_handle_t controller);
esp_err_t touch_sensor_start_continuous_scanning(touch_sensor_handle_t controller);
esp_err_t touch_sensor_stop_continuous_scanning(touch_sensor_handle_t controller);
esp_err_t touch_sensor_new_channel(touch_sensor_handle_t controller, int id, const touch_channel_config_t *config, touch_channel_handle_t *channel);
esp_err_t touch_sensor_del_channel(touch_channel_handle_t channel);
esp_err_t touch_channel_read_data(touch_channel_handle_t channel, touch_chan_data_type_t type, uint32_t *data);

#ifdef __cplusplus
}
#endif
