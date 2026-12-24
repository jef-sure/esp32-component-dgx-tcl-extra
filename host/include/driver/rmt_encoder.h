#pragma once
/* driver/rmt_encoder.h of ESP-IDF for its linux target: the one that copies symbols as they are. */
#include "driver/rmt_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct rmt_linux_encoder *rmt_encoder_handle_t;
typedef struct {} rmt_copy_encoder_config_t;

esp_err_t rmt_new_copy_encoder(const rmt_copy_encoder_config_t *config, rmt_encoder_handle_t *encoder);
esp_err_t rmt_del_encoder(rmt_encoder_handle_t encoder);

#ifdef __cplusplus
}
#endif
