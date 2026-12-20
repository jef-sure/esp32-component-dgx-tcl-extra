#include "dgx_assets.h"
#include "dgx_tcl.h"
#include "dgx_tcl_freertos.h"
#ifdef TUTORIAL_GPIO_EVENTS
#include "driver/gpio.h"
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
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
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
