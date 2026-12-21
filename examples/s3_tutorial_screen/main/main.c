#include "boards.h"
#include "boards_dgx.h"
#include "dgx_assets.h"
#include "dgx_fonts.h"
#include "dgx_tcl.h"
#include "dgx_tcl_draw.h"
#include "dgx_tcl_freertos.h"
#include "esp_log.h"
#ifdef TUTORIAL_BOARD_SETUP
#include "board_setup.h"
#endif

static const char *TAG = "tutorial";

void app_main(void)
{
    static dgx_tcl_memory_t memory = DGX_TCL_MEMORY_HEAP(64 * 1024);
    /* A full frame of the round display is 360 x 360 points of 16 bits, about 253 KB: large blocks
     * come from PSRAM. */
    static dgx_tcl_memory_t pixels = DGX_TCL_MEMORY_HEAP(600 * 1024);
    static dgx_tcl_t tcl;
    static dgx_tcl_unit_t module;

    /* The display of the board chosen at build time, whatever its panel and wires. */
    static board_display_t display;
    if (!board_display_init(&display)) {
        ESP_LOGE(TAG, "the board has no display, or it could not be set up");
        return;
    }
    dgx_screen_t *screen = board_dgx_screen(&display);
#ifdef TUTORIAL_BOARD_SETUP
    /* Wi-Fi from a phone and the time from the network. Without a network kept, this shows a QR
     * code on the display and waits for the phone, then restarts. */
    board_setup_start(&(board_setup_t){.name = "DGX-CLOCK", .pop = "dgx-tcl-clock", .screen = screen});
#endif

    dgx_tcl_config_t config = dgx_tcl_config_default(&memory);
    if (dgx_tcl_init(&tcl, &config) != DGX_TCL_OK) return;
    dgx_tcl_draw_memory(&pixels);
    if (dgx_tcl_ref_add(&tcl, "&screen", &dgx_tcl_draw_screen_type, screen) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&font", &dgx_tcl_draw_font_type, (void *)&dgx_font_font) != DGX_TCL_OK ||
        dgx_tcl_ref_add(&tcl, "&big", &dgx_tcl_draw_font_type, (void *)&dgx_font_big) != DGX_TCL_OK) return;
    if (dgx_tcl_load(&tcl, dgx_asset_lesson, dgx_asset_lesson_size, &module) == DGX_TCL_OK &&
        dgx_tcl_start(&tcl, &module, 0) == DGX_TCL_OK) {
        for (;;) dgx_tcl_step_wait(&tcl, 1000, -1);
    }
    dgx_tcl_deinit(&tcl);
}
