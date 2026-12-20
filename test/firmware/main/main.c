#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "sdkconfig.h"
#ifdef DGX_EXTRA_LOOPBACK
#include "loopback.h"
#endif
#if defined(DGX_EXTRA_UART_LOOPBACK)
#define TEST_ASSET dgx_asset_uart_loopback
#define TEST_ASSET_SIZE dgx_asset_uart_loopback_size
#elif defined(DGX_EXTRA_WIFI_EXTERNAL)
#define TEST_ASSET dgx_asset_wifi_external_config
#define TEST_ASSET_SIZE dgx_asset_wifi_external_config_size
#else
#define TEST_ASSET dgx_asset_peripherals
#define TEST_ASSET_SIZE dgx_asset_peripherals_size
#endif

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
#if defined(DGX_EXTRA_LOOPBACK) || defined(DGX_EXTRA_UART_LOOPBACK) || defined(CONFIG_DGX_TCL_EXTRA_MQTT)
    static dgx_tcl_ring_t messages;
    if (dgx_tcl_ring_init(&messages, 2048) != DGX_TCL_OK) return;
    config.ring = &messages;
#endif
    if (dgx_tcl_init(&tcl, &config) == DGX_TCL_OK) {
        if (dgx_tcl_load(&tcl, TEST_ASSET, TEST_ASSET_SIZE, &module) == DGX_TCL_OK &&
            dgx_tcl_start(&tcl, &module, 0) == DGX_TCL_OK) {
            while (dgx_tcl_step_wait(&tcl, 1000, -1) != -1) {
            }
        }
        dgx_tcl_deinit(&tcl);
    }
#ifdef DGX_EXTRA_LOOPBACK
    loopback_cleanup();
#endif
#if defined(DGX_EXTRA_LOOPBACK) || defined(DGX_EXTRA_UART_LOOPBACK) || defined(CONFIG_DGX_TCL_EXTRA_MQTT)
    dgx_tcl_ring_deinit(&messages);
#endif
}
