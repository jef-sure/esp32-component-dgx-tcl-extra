#pragma once

#include "dgx_tcl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The build adds each command set used by dgx_tcl_need() automatically.
 * For scripts loaded at run time, a program without build-time scripts
 * may add the sets it makes available using these functions. */
dgx_tcl_status_t dgx_tcl_extra_adc_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_pwm_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_i2c_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_spi_init(dgx_tcl_t *tcl);
dgx_tcl_status_t dgx_tcl_extra_uart_init(dgx_tcl_t *tcl);

#ifdef __cplusplus
}
#endif
