#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#if defined(CONFIG_DGX_TCL_EXTRA_I2S_TX) || defined(CONFIG_DGX_TCL_EXTRA_PWM_AUDIO)
#include "dgx_tcl_extra.h"
static const uint8_t pcm_bytes[] = {0, 64, 128, 192, 255, 192, 128, 64};
static const dgx_tcl_pcm_t pcm_sample = {
    .data = pcm_bytes, .size = sizeof pcm_bytes, .rate = 16000, .bits = 8, .channels = 1,
};
#endif
#ifdef DGX_EXTRA_LOOPBACK
#include "loopback.h"
#endif
#ifdef DGX_EXTRA_ROMFS_TEST
#include "test_pack.h"
#endif
#if defined(TEST_ASSET) /* named by the build, for DGX_EXTRA_SCRIPT */
#elif defined(DGX_EXTRA_UART_LOOPBACK)
#define TEST_ASSET dgx_asset_uart_loopback
#define TEST_ASSET_SIZE dgx_asset_uart_loopback_size
#elif defined(DGX_EXTRA_BLE_PAIR_SERVER)
#define TEST_ASSET dgx_asset_ble_pair_server
#define TEST_ASSET_SIZE dgx_asset_ble_pair_server_size
#elif defined(DGX_EXTRA_BLE_PAIR_CLIENT)
#define TEST_ASSET dgx_asset_ble_pair_client
#define TEST_ASSET_SIZE dgx_asset_ble_pair_client_size
#elif defined(DGX_EXTRA_WIFI_EXTERNAL)
#define TEST_ASSET dgx_asset_wifi_external_config
#define TEST_ASSET_SIZE dgx_asset_wifi_external_config_size
#else
#define TEST_ASSET dgx_asset_peripherals
#define TEST_ASSET_SIZE dgx_asset_peripherals_size
#endif

void app_main(void)
{
#ifdef CONFIG_DGX_TCL_EXTRA_CAMERA /* a picture is a value of the script, larger than the internal RAM holds */
    static const uint32_t psram = MALLOC_CAP_SPIRAM;
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(2 * 1024 * 1024);
    memory.arg = (void *)&psram;
#else
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(80 * 1024);
#endif
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
#if defined(DGX_EXTRA_LOOPBACK) || defined(DGX_EXTRA_UART_LOOPBACK) || defined(CONFIG_DGX_TCL_EXTRA_MQTT) || defined(CONFIG_DGX_TCL_EXTRA_BLE_GATT) || \
    defined(CONFIG_DGX_TCL_EXTRA_WIFI_AP)
    static dgx_tcl_ring_t messages;
    if (dgx_tcl_ring_init(&messages, 2048) != DGX_TCL_OK) return;
    config.ring = &messages;
#endif
    if (dgx_tcl_init(&tcl, &config) == DGX_TCL_OK) {
#if defined(CONFIG_DGX_TCL_EXTRA_I2S_TX) || defined(CONFIG_DGX_TCL_EXTRA_PWM_AUDIO)
        if (dgx_tcl_extra_pcm_add(&tcl, "&pcm_sample", &pcm_sample) != DGX_TCL_OK) {
            dgx_tcl_deinit(&tcl);
            return;
        }
#endif
#ifdef DGX_EXTRA_ROMFS_TEST
        if (!test_pack_add(&tcl)) {
            dgx_tcl_deinit(&tcl);
            return;
        }
#endif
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
#if defined(DGX_EXTRA_LOOPBACK) || defined(DGX_EXTRA_UART_LOOPBACK) || defined(CONFIG_DGX_TCL_EXTRA_MQTT) || defined(CONFIG_DGX_TCL_EXTRA_BLE_GATT) || \
    defined(CONFIG_DGX_TCL_EXTRA_WIFI_AP)
    dgx_tcl_ring_deinit(&messages);
#endif
}
