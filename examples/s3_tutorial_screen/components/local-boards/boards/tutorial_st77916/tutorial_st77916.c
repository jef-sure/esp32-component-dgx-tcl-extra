/*
 * The glue of tutorial_st77916, made by tools/boards_gen.py from components/local-boards/boards/tutorial_st77916/board.json: do not
 * edit by hand: edit the data and generate again (tools/check_boards.py checks the two agree).
 * The data of the board as tables, and the functions of the parts it starts: src/ reads the
 * tables, and what the board has not returns false there, so the contract of boards.h holds
 * at link.
 */
#include "boards.h"
#include "board_glue.h"

#include "sdkconfig.h"

#include "board_display.h"
#include "bus/dgx_qspi_esp32.h"
#include "drivers/st77916.h"

/* ESP32-S3 DevKit with a round 1.53-inch ST77916: The round 360x360 display of the screen lessons, connected to the ESP32-S3 DevKit by wires on QSPI. */

/* The buses of the board. */

/* Every bus of the board, its numbers by name: the kinds the component sets up and the
 * kinds it only keeps for the program, for a program that sets its own hardware up on the
 * board's wiring instead of copying pins. */
static const struct board_bus_field board_bus_fields[] = {{"uart.uart0", "rx", 44}, {"uart.uart0", "tx", 43}, {"qspi.spi2", "d0", 11}, {"qspi.spi2", "d1", 13}, {"qspi.spi2", "d2", 14}, {"qspi.spi2", "d3", 9}, {"qspi.spi2", "hz", 40000000}, {"qspi.spi2", "sclk", 12}, {"led", "data", 48}, {"usb_serial", "port", 0}};
const struct board_bus_table board_bus_table = {.fields = board_bus_fields, .count = sizeof(board_bus_fields) / sizeof(board_bus_fields[0])};

/* The hosts the board's buses claim, SPI and QSPI alike: spi2. */
static const int board_spi_hosts[] = {SPI2_HOST};
const struct board_spi_table board_spi_table = {.taken = board_spi_hosts, .taken_count = sizeof(board_spi_hosts) / sizeof(board_spi_hosts[0])};

/* The board wires no I2C bus: nothing for board_glue_i2c to make. */
const struct board_i2c_table board_i2c_table = {.count = 0};

/* screen_lcd: a 360x360 st77916 on qspi.spi2. */
static dgx_bus_protocols_t *display0_bus(void)
{
#if BOARDS_VERSION_JEF_SURE__DGX >= BOARDS_VERSION(0, 13, 0)
    return dgx_qspi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_11, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_9, GPIO_NUM_12, GPIO_NUM_10, 40000000);
#else
    return dgx_qspi_init(SPI2_HOST, SPI_DMA_CH_AUTO, GPIO_NUM_11, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_9, GPIO_NUM_12, GPIO_NUM_10, 40000000, 0);
#endif
}

static dgx_screen_t *display0_screen(dgx_bus_protocols_t *bus)
{
    return dgx_st77916_init(bus, GPIO_NUM_8, GPIO_NUM_18, 16, DgxScreenRGB);
}

static const struct board_display_panel display_panels[] = {
#if BOARDS_VERSION_JEF_SURE__DGX >= BOARDS_VERSION(0, 11, 1)
    {.name = "screen_lcd", .glass_w = 360, .glass_h = 360, .mm_w = 39, .mm_h = 39, .dir_x = DgxScreenLeftRight, .dir_y = DgxScreenTopBottom, .swap_xy = false, .backlight = GPIO_NUM_NC, .backlight_on = 1, .bus = display0_bus, .screen = display0_screen, .orientation = board_glue_screen_orientation},
#else
    {.name = "screen_lcd", .glass_w = 360, .glass_h = 360, .mm_w = 39, .mm_h = 39, .dir_x = DgxScreenLeftRight, .dir_y = DgxScreenTopBottom, .swap_xy = false, .backlight = GPIO_NUM_NC, .backlight_on = 1, .bus = display0_bus, .screen = display0_screen, .orientation = dgx_st77916_orientation},
#endif
};
static struct board_display_started displays_started[1];
const struct board_display_table board_display_table = {.panels = display_panels, .started = displays_started, .count = 1};

const struct board_touch_table board_touch_table = {.count = 0};

const struct board_sound_table board_sound_table = {.count = 0};

static const struct board_button_entry button_entries[] = {{.name = "boot", .pin = 0, .active_low = true}};
const struct board_button_table board_button_table = {.entries = button_entries, .count = 1};

const struct board_radio_table board_radio_table = {.count = 0};

const struct board_ethernet_table board_ethernet_table = {.count = 0};

const struct board_sensor_table board_sensor_table = {.count = 0};

/* What the board is, for board_info(). */
const struct board_data board_data = {.name = "tutorial_st77916", .title = "ESP32-S3 DevKit with a round 1.53-inch ST77916", .target = "esp32s3"};
