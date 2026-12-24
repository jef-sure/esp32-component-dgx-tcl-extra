#pragma once
/* esp_private/esp_clk.h of ESP-IDF for its linux target, as far as this component uses it. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Of the processor of the computer, at its fastest; 0 when the system does not tell. More than the int of a chip holds. */
int64_t esp_clk_cpu_freq(void);

#ifdef __cplusplus
}
#endif
