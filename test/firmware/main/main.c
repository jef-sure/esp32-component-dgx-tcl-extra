#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#ifdef DGX_EXTRA_LOOPBACK
#include "loopback.h"
#endif

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
#ifdef DGX_EXTRA_LOOPBACK
    static dgx_tcl_ring_t messages;
    if (dgx_tcl_ring_init(&messages, 2048) != DGX_TCL_OK) return;
    config.ring = &messages;
#endif
    if (dgx_tcl_init(&tcl, &config) == DGX_TCL_OK) {
        if (dgx_tcl_load(&tcl, dgx_asset_peripherals, dgx_asset_peripherals_size, &module) == DGX_TCL_OK &&
            dgx_tcl_start(&tcl, &module, 0) == DGX_TCL_OK) {
            while (dgx_tcl_step_wait(&tcl, 1000, -1) != -1) {
            }
        }
        dgx_tcl_deinit(&tcl);
    }
#ifdef DGX_EXTRA_LOOPBACK
    loopback_cleanup();
    dgx_tcl_ring_deinit(&messages);
#endif
}
