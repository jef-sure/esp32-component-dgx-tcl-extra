#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_extra.h"
#include "dgx_tcl_freertos.h"
#include "esp_private/partition_linux.h"
#include "test_pack.h"

#define MODULE(name) {#name, dgx_asset_##name, dgx_asset_##name##_size}

static const uint8_t pcm_bytes[] = {0, 64, 128, 192, 255, 192, 128, 64};
static const dgx_tcl_pcm_t pcm_sample = {.data = pcm_bytes, .size = sizeof pcm_bytes, .rate = 16000, .bits = 8, .channels = 1};

/* The module the variable TEST names; the program ends with 0 when its scripts have run without an error. */
void app_main(void)
{
    const struct {const char *name; const uint8_t *data; size_t size;} modules[] = {
        MODULE(unconnected), MODULE(storage), MODULE(uart_loopback), MODULE(pair), MODULE(port_errors), MODULE(cut_wire),
        MODULE(network), MODULE(portal), MODULE(mqtt), MODULE(outside), MODULE(peripherals), MODULE(camera_checks), MODULE(silence), MODULE(sound_i2s),
        MODULE(sound_pwm), MODULE(pack), MODULE(mixer), MODULE(mixer_i2s), MODULE(mixer_pwm), MODULE(mp3), MODULE(mp3_22050), MODULE(mp3_48000), MODULE(mp3_16000), MODULE(radio), MODULE(codec),
        MODULE(thermometers), MODULE(esp_now_pair), MODULE(restart), MODULE(watchdog), MODULE(deep_sleep),
    };
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(16 * 1024 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;
    static dgx_tcl_ring_t messages;
    const char *test = getenv("TEST");
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (!test || dgx_tcl_ring_init(&messages, 2048) != DGX_TCL_OK) exit(2);
    config.ring = &messages;
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK || dgx_tcl_extra_pcm_add(&tcl, "&pcm_sample", &pcm_sample) != DGX_TCL_OK || !test_pack_add(&tcl)) exit(2);
    for (size_t i = 0; i < sizeof modules / sizeof *modules; ++i) {
        if (strcmp(modules[i].name, test)) continue;
        if (dgx_tcl_load(&tcl, modules[i].data, modules[i].size, &module) != DGX_TCL_OK ||
            dgx_tcl_start(&tcl, &module, 0) != DGX_TCL_OK) break;
        while (dgx_tcl_step_wait(&tcl, 1000, -1) != -1) {
        }
        dgx_tcl_deinit(&tcl);
        dgx_tcl_ring_deinit(&messages);
        fflush(stdout);
        /* the flash of this run, which ESP-IDF leaves in /tmp */
        if (esp_partition_get_file_mmap_ctrl_act()->flash_file_name[0]) unlink(esp_partition_get_file_mmap_ctrl_act()->flash_file_name);
        /* a script that failed has not printed its last line, which run.py looks for */
        exit(0);
    }
    exit(2);
}
