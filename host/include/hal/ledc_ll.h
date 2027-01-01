#pragma once
/*
 * hal/ledc_ll.h of ESP-IDF for its linux target, as far as pwm_audio uses it: the callback of its timer sets the duty of
 * each sample here, and driver/gptimer.h beside it takes the duty for the sound.
 */
#include "driver/ledc.h"
#include "esp_idf_version.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t duty[SOC_LEDC_CHANNEL_NUM];
} ledc_dev_t;

extern ledc_dev_t ledc_linux;
/* The duty the task set last: each timer calls back from a task of its own. */
extern _Thread_local uint32_t ledc_linux_duty;

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 1, 0)
#define LEDC_LL_GET_HW(group) ((void)(group), &ledc_linux)
#else
#define LEDC_LL_GET_HW() (&ledc_linux)
#endif

static inline void ledc_ll_set_duty_int_part(ledc_dev_t *hw, ledc_mode_t mode, ledc_channel_t channel, uint32_t duty)
{
    hw->duty[channel] = ledc_linux_duty = duty;
}

static inline void ledc_ll_set_sig_out_en(ledc_dev_t *hw, ledc_mode_t mode, ledc_channel_t channel, bool enable) {}
static inline void ledc_ll_set_duty_start(ledc_dev_t *hw, ledc_mode_t mode, ledc_channel_t channel) {}
static inline void ledc_ll_ls_channel_update(ledc_dev_t *hw, ledc_mode_t mode, ledc_channel_t channel) {}

#ifdef __cplusplus
}
#endif
