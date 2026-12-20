#include <pthread.h>
#include <stdlib.h>

#include "driver/touch_sens.h"
#include "esp_log.h"
#include "esp_idf_version.h"
#if ESP_IDF_VERSION_MAJOR >= 6
#include "hal/touch_sensor_periph.h"
#else
#include "soc/touch_sensor_periph.h"
#endif
#include "extra_touch_tcl.h"

struct dgx_tcl_touch {
    touch_channel_handle_t channel;
    int id;
};

/* The touch channels share one controller. Configure a new channel in the
 * disabled state and let the hardware keep scanning between script reads. */
static pthread_mutex_t touch_lock = PTHREAD_MUTEX_INITIALIZER;
static touch_sensor_handle_t controller;
static bool enabled;
static bool scanning;
static uint32_t channels;

#if SOC_TOUCH_SENSOR_VERSION == 1
static touch_sensor_sample_config_t sample_config[] = {
    TOUCH_SENSOR_V1_DEFAULT_SAMPLE_CONFIG(5.0, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_1V7),
};
static const touch_channel_config_t channel_config = {
    .abs_active_thresh = {1000}, .charge_speed = TOUCH_CHARGE_SPEED_7,
    .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT, .group = TOUCH_CHAN_TRIG_GROUP_BOTH,
};
#elif SOC_TOUCH_SENSOR_VERSION == 2
static touch_sensor_sample_config_t sample_config[] = {
    TOUCH_SENSOR_V2_DEFAULT_SAMPLE_CONFIG(500, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_2V2),
};
static const touch_channel_config_t channel_config = {
    .active_thresh = {2000}, .charge_speed = TOUCH_CHARGE_SPEED_7, .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT,
};
#elif SOC_TOUCH_SENSOR_VERSION == 3
static touch_sensor_sample_config_t sample_config[] = {
    TOUCH_SENSOR_V3_DEFAULT_SAMPLE_CONFIG2(3, 29, 8, 3),
};
static const touch_channel_config_t channel_config = {.active_thresh = {1000}};
#endif

static esp_err_t open_controller(void)
{
    const touch_sensor_config_t config = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, sample_config);
    esp_err_t err = touch_sensor_new_controller(&config, &controller);
#if SOC_TOUCH_SENSOR_VERSION == 1 || SOC_TOUCH_SENSOR_VERSION == 3
    if (err == ESP_OK) {
        const touch_sensor_filter_config_t filter = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();
        err = touch_sensor_config_filter(controller, &filter);
        if (err != ESP_OK) {
            touch_sensor_del_controller(controller);
            controller = NULL;
        }
    }
#endif
    return err;
}

static esp_err_t stop_controller(void)
{
    if (scanning) {
        esp_err_t err = touch_sensor_stop_continuous_scanning(controller);
        if (err != ESP_OK) return err;
        scanning = false;
    }
    if (enabled) {
        esp_err_t err = touch_sensor_disable(controller);
        if (err != ESP_OK) return err;
        enabled = false;
    }
    return ESP_OK;
}

static esp_err_t start_controller(void)
{
    if (!enabled) {
        esp_err_t err = touch_sensor_enable(controller);
        if (err != ESP_OK) return err;
        enabled = true;
    }
    if (!scanning) {
        esp_err_t err = touch_sensor_start_continuous_scanning(controller);
        if (err != ESP_OK) return err;
        scanning = true;
    }
    return ESP_OK;
}

static void restore_controller(void)
{
    esp_err_t err;
    if (channels) {
        err = start_controller();
    } else {
        err = stop_controller();
        if (err == ESP_OK) err = touch_sensor_del_controller(controller);
        if (err == ESP_OK) controller = NULL;
    }
    if (err != ESP_OK) ESP_LOGE("tcl_touch", "controller: %s", esp_err_to_name(err));
}

static esp_err_t add_channel(dgx_tcl_touch_t *touch)
{
    const uint32_t bit = UINT32_C(1) << touch->id;
    if (channels & bit) return ESP_ERR_INVALID_STATE;
    esp_err_t err = controller ? stop_controller() : open_controller();
    if (err != ESP_OK) {
        if (controller) restore_controller();
        return err;
    }
    err = touch_sensor_new_channel(controller, touch->id, &channel_config, &touch->channel);
    if (err == ESP_OK) {
        channels |= bit;
        err = start_controller();
        if (err != ESP_OK) {
            esp_err_t cleanup = stop_controller();
            if (cleanup == ESP_OK) cleanup = touch_sensor_del_channel(touch->channel);
            if (cleanup == ESP_OK) channels &= ~bit;
            else ESP_LOGE("tcl_touch", "remove channel: %s", esp_err_to_name(cleanup));
        }
    }
    if (err != ESP_OK) restore_controller();
    return err;
}

void dgx_tcl_touch_free(dgx_tcl_touch_t *touch)
{
    pthread_mutex_lock(&touch_lock);
    esp_err_t err = stop_controller();
    if (err == ESP_OK) err = touch_sensor_del_channel(touch->channel);
    if (err == ESP_OK) channels &= ~(UINT32_C(1) << touch->id);
    else ESP_LOGE("tcl_touch", "remove channel: %s", esp_err_to_name(err));
    restore_controller();
    pthread_mutex_unlock(&touch_lock);
    free(touch);
}

dgx_tcl_status_t dgx_tcl_touch_touch_new(dgx_tcl_call_t *call, int32_t pin)
{
    if (pin < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    int id = TOUCH_MIN_CHAN_ID;
    for (; id <= TOUCH_MAX_CHAN_ID; ++id)
        if (touch_sensor_channel_io_map[id] == pin) break;
    if (id > TOUCH_MAX_CHAN_ID) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_touch_t *touch = calloc(1, sizeof *touch);
    if (!touch) return extra_error(call, ESP_ERR_NO_MEM);
    touch->id = id;
    pthread_mutex_lock(&touch_lock);
    esp_err_t err = add_channel(touch);
    pthread_mutex_unlock(&touch_lock);
    if (err != ESP_OK) {
        free(touch);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, touch);
}

dgx_tcl_status_t dgx_tcl_touch_touch_read(dgx_tcl_call_t *call, dgx_tcl_touch_t *self)
{
    uint32_t value[TOUCH_SAMPLE_CFG_NUM] = {0};
#if SOC_TOUCH_SENSOR_VERSION == 1 || SOC_TOUCH_SENSOR_VERSION == 3
    const touch_chan_data_type_t type = TOUCH_CHAN_DATA_TYPE_SMOOTH;
#else
    const touch_chan_data_type_t type = TOUCH_CHAN_DATA_TYPE_RAW;
#endif
    pthread_mutex_lock(&touch_lock);
    esp_err_t err = start_controller();
    if (err == ESP_OK) err = touch_channel_read_data(self->channel, type, value);
    pthread_mutex_unlock(&touch_lock);
    return err == ESP_OK ? dgx_tcl_return_int(call, value[0]) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_touch_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_touch_commands, NULL);
}
