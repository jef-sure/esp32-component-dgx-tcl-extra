#pragma once
/* esp_flash.h of ESP-IDF for its linux target: the size of the flash, for esp info. */
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct esp_flash_t esp_flash_t;

/* chip: NULL, the main flash */
esp_err_t esp_flash_get_size(esp_flash_t *chip, uint32_t *size);

#ifdef __cplusplus
}
#endif
