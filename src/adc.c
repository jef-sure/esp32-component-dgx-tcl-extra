#include <pthread.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "soc/soc_caps.h"
#include "extra_adc_tcl.h"

/* The oneshot driver allocates a whole ADC unit, even for one input. All
 * inputs made by this set share the unit and configure their own channel. */
static pthread_mutex_t adc_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    adc_oneshot_unit_handle_t handle;
    uint32_t channels;
} units[SOC_ADC_PERIPH_NUM];

struct extra_adc {
    adc_unit_t unit;
    adc_channel_t channel;
    adc_atten_t atten;
    adc_oneshot_unit_handle_t handle;
    adc_cali_handle_t calibration;
};

static esp_err_t acquire_channel(dgx_tcl_adc_t *adc)
{
    const uint32_t bit = UINT32_C(1) << adc->channel;
    pthread_mutex_lock(&adc_lock);
    esp_err_t err = ESP_OK;
    if (units[adc->unit].channels & bit) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        if (!units[adc->unit].handle) {
            const adc_oneshot_unit_init_cfg_t config = {.unit_id = adc->unit};
            err = adc_oneshot_new_unit(&config, &units[adc->unit].handle);
        }
        if (err == ESP_OK) {
            const adc_oneshot_chan_cfg_t config = {.atten = adc->atten, .bitwidth = ADC_BITWIDTH_DEFAULT};
            err = adc_oneshot_config_channel(units[adc->unit].handle, adc->channel, &config);
            if (err == ESP_OK) {
                units[adc->unit].channels |= bit;
                adc->handle = units[adc->unit].handle;
            } else if (!units[adc->unit].channels) {
                adc_oneshot_del_unit(units[adc->unit].handle);
                units[adc->unit].handle = NULL;
            }
        }
    }
    pthread_mutex_unlock(&adc_lock);
    return err;
}

void dgx_tcl_adc_free(dgx_tcl_adc_t *adc)
{
    if (adc->calibration) {
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
        adc_cali_delete_scheme_curve_fitting(adc->calibration);
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
        adc_cali_delete_scheme_line_fitting(adc->calibration);
#endif
    }
    if (adc->handle) {
        pthread_mutex_lock(&adc_lock);
        units[adc->unit].channels &= ~(UINT32_C(1) << adc->channel);
        if (!units[adc->unit].channels) {
            adc_oneshot_del_unit(units[adc->unit].handle);
            units[adc->unit].handle = NULL;
        }
        pthread_mutex_unlock(&adc_lock);
    }
    free(adc);
}

dgx_tcl_status_t dgx_tcl_adc_adc_new(dgx_tcl_call_t *call, int32_t pin, float atten)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(pin)) return extra_error(call, ESP_ERR_INVALID_ARG);
    adc_atten_t attenuation;
    if (atten == 0.0f) attenuation = ADC_ATTEN_DB_0;
    else if (atten == 2.5f) attenuation = ADC_ATTEN_DB_2_5;
    else if (atten == 6.0f) attenuation = ADC_ATTEN_DB_6;
    else if (atten == 12.0f) attenuation = ADC_ATTEN_DB_12;
    else return dgx_tcl_error(call, DGX_TCL_LIT("attenuation must be 0, 2.5, 6 or 12 dB"));

    adc_unit_t unit;
    adc_channel_t channel;
    esp_err_t err = adc_oneshot_io_to_channel(pin, &unit, &channel);
    if (err != ESP_OK) return extra_error(call, err);
    dgx_tcl_adc_t *adc = calloc(1, sizeof *adc);
    if (!adc) return extra_error(call, ESP_ERR_NO_MEM);
    adc->unit = unit;
    adc->channel = channel;
    adc->atten = attenuation;
    err = acquire_channel(adc);
    if (err != ESP_OK) {
        free(adc);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, adc);
}

dgx_tcl_status_t dgx_tcl_adc_adc_read(dgx_tcl_call_t *call, dgx_tcl_adc_t *self)
{
    int raw;
    esp_err_t err = adc_oneshot_read(self->handle, self->channel, &raw);
    return err == ESP_OK ? dgx_tcl_return_int(call, raw) : extra_error(call, err);
}

static esp_err_t calibrate(dgx_tcl_adc_t *adc)
{
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t config = {
        .unit_id = adc->unit, .chan = adc->channel, .atten = adc->atten, .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    return adc_cali_create_scheme_curve_fitting(&config, &adc->calibration);
#elif ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
    const adc_cali_line_fitting_config_t config = {
        .unit_id = adc->unit, .atten = adc->atten, .bitwidth = ADC_BITWIDTH_DEFAULT,
#if CONFIG_IDF_TARGET_ESP32
        .default_vref = 1100,
#endif
    };
    return adc_cali_create_scheme_line_fitting(&config, &adc->calibration);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

dgx_tcl_status_t dgx_tcl_adc_adc_millivolts(dgx_tcl_call_t *call, dgx_tcl_adc_t *self)
{
    esp_err_t err = self->calibration ? ESP_OK : calibrate(self);
    if (err != ESP_OK) return extra_error(call, err);
    int raw, mv;
    err = adc_oneshot_read(self->handle, self->channel, &raw);
    if (err == ESP_OK) err = adc_cali_raw_to_voltage(self->calibration, raw, &mv);
    return err == ESP_OK ? dgx_tcl_return_int(call, mv) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_adc_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_adc_commands, NULL);
}
