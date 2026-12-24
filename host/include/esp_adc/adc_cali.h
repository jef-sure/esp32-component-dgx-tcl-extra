#pragma once
/* esp_adc/adc_cali.h of ESP-IDF for its linux target; see adc_oneshot.h beside it. */
#include "esp_adc/adc_oneshot.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct adc_cali_scheme *adc_cali_handle_t;

esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t calibration, int raw, int *millivolts);

#ifdef __cplusplus
}
#endif
