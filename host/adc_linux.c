#include "driver/gpio.h"
#include "esp_adc/adc_cali_scheme.h"
#include "unconnected.h"

enum { INPUTS = 32 };

struct adc_oneshot_unit {
    adc_unit_t id;
};

struct adc_cali_scheme {
    adc_atten_t atten;
};

static struct adc_oneshot_unit units[SOC_ADC_PERIPH_NUM] = {{ADC_UNIT_1}, {ADC_UNIT_2}};
static struct adc_cali_scheme schemes[] = {{ADC_ATTEN_DB_0}, {ADC_ATTEN_DB_2_5}, {ADC_ATTEN_DB_6}, {ADC_ATTEN_DB_12}};

esp_err_t adc_oneshot_io_to_channel(int pin, adc_unit_t *unit, adc_channel_t *channel)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX) return ESP_ERR_INVALID_ARG;
    *unit = pin / INPUTS;
    *channel = pin % INPUTS;
    return ESP_OK;
}

esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *config, adc_oneshot_unit_handle_t *unit)
{
    *unit = &units[config->unit_id];
    return ESP_OK;
}

esp_err_t adc_oneshot_del_unit(adc_oneshot_unit_handle_t unit)
{
    return ESP_OK;
}

esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t unit, adc_channel_t channel, const adc_oneshot_chan_cfg_t *config)
{
    UNCONNECTED("the ADC input on GPIO %d is connected to nothing and reads 0", unit->id * INPUTS + channel);
    return ESP_OK;
}

esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t unit, adc_channel_t channel, int *raw)
{
    *raw = 0;
    return ESP_OK;
}

esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *config, adc_cali_handle_t *calibration)
{
    *calibration = &schemes[config->atten];
    return ESP_OK;
}

esp_err_t adc_cali_delete_scheme_curve_fitting(adc_cali_handle_t calibration)
{
    return ESP_OK;
}

esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t calibration, int raw, int *millivolts)
{
    static const int full[] = {[ADC_ATTEN_DB_0] = 950, [ADC_ATTEN_DB_2_5] = 1250, [ADC_ATTEN_DB_6] = 1750, [ADC_ATTEN_DB_12] = 3100};
    *millivolts = raw * full[calibration->atten] / 4095;
    return ESP_OK;
}
