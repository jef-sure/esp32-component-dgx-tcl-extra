#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#ifdef TUTORIAL_GPIO_EVENTS
#include "driver/gpio.h"
#endif
#ifdef TUTORIAL_SOUNDS
#include "dgx_tcl_extra.h"
#include "tutorial_sounds.h"
static const dgx_tcl_sounds_blob_t sounds = {tutorial_sounds, tutorial_sounds_size};
#endif
#ifdef TUTORIAL_PACK
#include "dgx_romfs.h"
#include "dgx_tcl_romfs.h"
static dgx_romfs_t res;
#endif

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(48 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;
    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
#ifdef TUTORIAL_GPIO_EVENTS
    static dgx_tcl_queue_t events;
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    if (dgx_tcl_queue_init(&events, 16) != DGX_TCL_OK) return;
    config.queue = &events;
#endif
#ifdef TUTORIAL_MESSAGES
    /* Write events of a Bluetooth characteristic reach the script here. */
    static dgx_tcl_ring_t messages;
    if (dgx_tcl_ring_init(&messages, 2048) != DGX_TCL_OK) return;
    config.ring = &messages;
#endif
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
#ifdef TUTORIAL_SOUNDS
    /* The script opens the sounds built into the program by this name. */
    if (dgx_tcl_extra_sounds_add(&tcl, "&sounds", &sounds) != DGX_TCL_OK) return;
#endif
#ifdef TUTORIAL_PACK
    /* The script names the files of the partition res by this name and a path. */
    ESP_ERROR_CHECK(dgx_romfs_open_partition("res", &res));
    if (dgx_tcl_ref_add(&tcl, "&res", &dgx_tcl_romfs_pack_type, &res) != DGX_TCL_OK) return;
#endif
    if (dgx_tcl_load(&tcl, dgx_asset_lesson, dgx_asset_lesson_size, &module) == DGX_TCL_OK &&
        dgx_tcl_start(&tcl, &module, 0) == DGX_TCL_OK) {
        /* A script may be waiting for a pin event with no time deadline.
         * Keep stepping the interpreter in that case as well. */
        for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
    }
    dgx_tcl_deinit(&tcl);
#ifdef TUTORIAL_GPIO_EVENTS
    dgx_tcl_queue_deinit(&events);
#endif
}
