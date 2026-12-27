/* Restart, deep sleep and what woke the chip, a watchdog the script feeds, and bytes that outlive both in RTC memory. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "esp_attr.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_private/system_internal.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "extra_esp_tcl.h"
#if CONFIG_IDF_TARGET_LINUX
#define RTC_MEMORY 1
#define KEPT_ATTR /* ordinary memory: gone with the program */
#else
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_sleep.h"
#include "hal/rtc_hal.h"
#include "soc/soc_caps.h"
#if SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
#include "driver/rtc_io.h"
#endif
#define RTC_MEMORY SOC_RTC_MEM_SUPPORTED
#define KEPT_ATTR RTC_NOINIT_ATTR
#endif

/* ---- Restart ---- */

/* What the scripts have printed goes out before the chip stops. */
static void flush_output(void)
{
    fflush(stdout);
    fsync(fileno(stdout));
}

dgx_tcl_status_t dgx_tcl_esp_restart(dgx_tcl_call_t *call)
{
    flush_output();
    esp_restart();
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_esp_reset_reason(dgx_tcl_call_t *call)
{
    const char *name = "unknown";
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: name = "power_on"; break;
    case ESP_RST_EXT: name = "external"; break;
    case ESP_RST_SW: name = "restart"; break;
    case ESP_RST_PANIC: name = "panic"; break;
    case ESP_RST_INT_WDT: name = "interrupt_watchdog"; break;
    case ESP_RST_TASK_WDT: name = "watchdog"; break;
    case ESP_RST_WDT: name = "other_watchdog"; break;
    case ESP_RST_DEEPSLEEP: name = "deep_sleep"; break;
    case ESP_RST_BROWNOUT: name = "brownout"; break;
    case ESP_RST_USB: name = "usb"; break;
    case ESP_RST_JTAG: name = "jtag"; break;
    default: break;
    }
    return dgx_tcl_return_str(call, name, strlen(name));
}

/* ---- Deep sleep ---- */

#if CONFIG_IDF_TARGET_LINUX
static esp_err_t wake_on_pins(uint64_t pins, bool high, bool pull)
{
    return ESP_OK;
}

static bool wakes(int32_t pin)
{
    return pin < 64;
}

static void release_pins(void)
{
}

/* The program ends as the chip stops; nothing starts it again. */
static esp_err_t sleep_now(int32_t ms)
{
    ESP_LOGW("linux", "deep sleep ends the program");
    flush_output();
    esp_restart();
    return ESP_OK;
}
#elif SOC_DEEP_SLEEP_SUPPORTED
static bool wakes(int32_t pin)
{
    return pin < GPIO_NUM_MAX && esp_sleep_is_valid_wakeup_gpio(pin);
}

#if SOC_PM_SUPPORT_EXT1_WAKEUP
/* The pins of the last sleep: they stay with the low-power part of the chip after it. A chip that cannot remember them
 * gives back every pin able to wake it. */
#if SOC_RTC_MEM_SUPPORTED
static RTC_DATA_ATTR uint64_t sleep_pins;
#else
static uint64_t sleep_pins = UINT64_MAX;
#endif
#endif

static void release_pins(void)
{
#if SOC_PM_SUPPORT_EXT1_WAKEUP
    for (int pin = 0; esp_reset_reason() == ESP_RST_DEEPSLEEP && pin < GPIO_NUM_MAX; ++pin) {
        if (!(sleep_pins >> pin & 1) || !wakes(pin)) continue;
#if SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
        /* the clock of these pins is off after a restart, and without it their resistors stay as they were */
        rtc_gpio_init(pin);
        if (GPIO_IS_VALID_OUTPUT_GPIO(pin)) {
            rtc_gpio_pullup_dis(pin);
            rtc_gpio_pulldown_dis(pin);
        }
        rtc_gpio_deinit(pin);
#else
        gpio_hold_dis(pin);
#endif
    }
    sleep_pins = 0;
#endif
}

static esp_err_t wake_on_pins(uint64_t pins, bool high, bool pull)
{
#if SOC_PM_SUPPORT_EXT1_WAKEUP
    esp_sleep_ext1_wakeup_mode_t mode = ESP_EXT1_WAKEUP_ANY_HIGH;
    if (!high) {
#if CONFIG_IDF_TARGET_ESP32
        /* the ESP32 wakes when all the pins are low, which for one pin is the same */
        if (pins & (pins - 1)) return ESP_ERR_NOT_SUPPORTED;
        mode = ESP_EXT1_WAKEUP_ALL_LOW;
#else
        mode = ESP_EXT1_WAKEUP_ANY_LOW;
#endif
    }
    esp_err_t err = esp_sleep_enable_ext1_wakeup(pins, mode);
#if SOC_PMU_SUPPORTED
    /* ESP-IDF turns the pins on before it writes their level, so a pin at the level of the previous sleep would wake the
     * chip at once. Here the level is written first, for no pins. */
    if (err == ESP_OK) rtc_hal_ext1_set_wakeup_pins(0, high ? UINT32_MAX : 0);
#endif
    for (int pin = 0; pin < GPIO_NUM_MAX && err == ESP_OK; ++pin) {
        if (!(pins >> pin & 1)) continue;
#if SOC_RTCIO_INPUT_OUTPUT_SUPPORTED
        /* the pins of the ESP32 that are inputs only have no resistors to turn on or off */
        if (!GPIO_IS_VALID_OUTPUT_GPIO(pin)) continue;
        err = rtc_gpio_init(pin);
        if (err == ESP_OK) err = pull && !high ? rtc_gpio_pullup_en(pin) : rtc_gpio_pullup_dis(pin);
        if (err == ESP_OK) err = pull && high ? rtc_gpio_pulldown_en(pin) : rtc_gpio_pulldown_dis(pin);
#else
        err = pull && !high ? gpio_pullup_en(pin) : gpio_pullup_dis(pin);
        if (err == ESP_OK) err = pull && high ? gpio_pulldown_en(pin) : gpio_pulldown_dis(pin);
#endif
    }
#if SOC_PM_SUPPORT_RTC_PERIPH_PD
    /* the resistors work while this domain has power */
    if (err == ESP_OK) err = esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
#endif
    if (err == ESP_OK) sleep_pins = pins;
    return err;
#elif SOC_GPIO_SUPPORT_HP_PERIPH_PD_SLEEP_WAKEUP || SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
    /* ESP-IDF turns the resistors on by itself, by an option of the build */
#if CONFIG_ESP_SLEEP_GPIO_ENABLE_INTERNAL_RESISTORS
    if (!pull) return ESP_ERR_NOT_SUPPORTED;
#endif
#if SOC_GPIO_SUPPORT_HP_PERIPH_PD_SLEEP_WAKEUP
    return esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(pins, high ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
#else
    return esp_deep_sleep_enable_gpio_wakeup(pins, high ? ESP_GPIO_WAKEUP_GPIO_HIGH : ESP_GPIO_WAKEUP_GPIO_LOW);
#endif
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static esp_err_t sleep_now(int32_t ms)
{
    if (ms) {
        esp_err_t err = esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000);
        if (err != ESP_OK) return err;
    }
    flush_output();
    esp_deep_sleep_start();
    return ESP_OK;
}
#else
static esp_err_t wake_on_pins(uint64_t pins, bool high, bool pull)
{
    return ESP_ERR_NOT_SUPPORTED;
}

static bool wakes(int32_t pin)
{
    return false;
}

static void release_pins(void)
{
}

static esp_err_t sleep_now(int32_t ms)
{
    return ESP_ERR_NOT_SUPPORTED;
}
#endif

dgx_tcl_status_t dgx_tcl_esp_deep_sleep(dgx_tcl_call_t *call, int32_t time, dgx_tcl_list_t pins, dgx_tcl_esp_level_t level, bool pull)
{
    size_t count = dgx_tcl_list_count(pins);
    if (time < 0 || (!time && !count)) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint64_t mask = 0;
    for (size_t i = 0; i < count; ++i) {
        int32_t pin;
        if (dgx_tcl_list_int(call, pins, i, &pin) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (pin < 0 || !wakes(pin)) return extra_error(call, ESP_ERR_INVALID_ARG);
        mask |= UINT64_C(1) << pin;
    }
#if !CONFIG_IDF_TARGET_LINUX && SOC_DEEP_SLEEP_SUPPORTED
    /* what an earlier call that failed has left */
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
#endif
    esp_err_t err = mask ? wake_on_pins(mask, level == DGX_TCL_ESP_LEVEL_HIGH, pull) : ESP_OK;
    if (err == ESP_OK) err = sleep_now(time);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_esp_wakeup(dgx_tcl_call_t *call)
{
    char causes[32] = "";
    char numbers[64 * 3 + 1] = "";
#if !CONFIG_IDF_TARGET_LINUX && SOC_DEEP_SLEEP_SUPPORTED
    if (esp_reset_reason() == ESP_RST_DEEPSLEEP) {
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
        uint32_t bits = esp_sleep_get_wakeup_causes();
#else
        uint32_t bits = UINT32_C(1) << esp_sleep_get_wakeup_cause();
#endif
        const uint32_t pin_bits = 1u << ESP_SLEEP_WAKEUP_EXT0 | 1u << ESP_SLEEP_WAKEUP_EXT1 | 1u << ESP_SLEEP_WAKEUP_GPIO;
        const uint32_t known = pin_bits | 1u << ESP_SLEEP_WAKEUP_TIMER | 1u << ESP_SLEEP_WAKEUP_TOUCHPAD | 1u << ESP_SLEEP_WAKEUP_UNDEFINED;
        if (bits & 1u << ESP_SLEEP_WAKEUP_TIMER) strcat(causes, " timer");
        if (bits & pin_bits) strcat(causes, " pins");
        if (bits & 1u << ESP_SLEEP_WAKEUP_TOUCHPAD) strcat(causes, " touch");
        if (bits & ~known) strcat(causes, " other");
        uint64_t pins = 0;
#if SOC_PM_SUPPORT_EXT1_WAKEUP
        if (bits & 1u << ESP_SLEEP_WAKEUP_EXT1) pins |= esp_sleep_get_ext1_wakeup_status();
#endif
#if SOC_GPIO_SUPPORT_HP_PERIPH_PD_SLEEP_WAKEUP || SOC_GPIO_SUPPORT_DEEPSLEEP_WAKEUP
        if (bits & 1u << ESP_SLEEP_WAKEUP_GPIO) pins |= esp_sleep_get_gpio_wakeup_status();
#endif
        for (int pin = 0; pin < 64; ++pin) {
            if (pins >> pin & 1) snprintf(numbers + strlen(numbers), sizeof numbers - strlen(numbers), " %d", pin);
        }
    }
#endif
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("causes")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, causes + (causes[0] == ' '), strlen(causes + (causes[0] == ' '))) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("pins")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, numbers + (numbers[0] == ' '), strlen(numbers + (numbers[0] == ' '))) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}

/* ---- Watchdog ---- */

static esp_timer_handle_t watchdog;

/* Runs in the task of esp_timer, above those of a program. Something is stuck, maybe with a lock of the output or of a
 * driver taken, so neither the log nor the shutdown handlers of esp_restart() are called. */
static void watchdog_expired(void *arg)
{
#if CONFIG_IDF_TARGET_LINUX
    printf("the script has not fed the watchdog\n");
#else
    esp_rom_printf("the script has not fed the watchdog\n");
    esp_reset_reason_set_hint(ESP_RST_TASK_WDT);
    vTaskSuspendAll();
#endif
    esp_restart_noos();
}

dgx_tcl_status_t dgx_tcl_esp_watchdog(dgx_tcl_call_t *call, int32_t ms)
{
    if (ms < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!watchdog) {
        if (!ms) return DGX_TCL_OK;
        const esp_timer_create_args_t config = {.callback = watchdog_expired, .name = "tcl_watchdog"};
        esp_err_t err = esp_timer_create(&config, &watchdog);
        if (err != ESP_OK) return extra_error(call, err);
    }
    esp_timer_stop(watchdog);
    esp_err_t err = ms ? esp_timer_start_once(watchdog, (uint64_t)ms * 1000) : ESP_OK;
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

/* ---- Memory that outlives a restart ---- */

#if RTC_MEMORY && CONFIG_DGX_TCL_EXTRA_RTC_BYTES
/* Garbage after the power has been off: the checksum, which covers the size too, tells. */
static KEPT_ATTR struct {
    uint32_t crc;
    uint32_t size;
    uint8_t data[CONFIG_DGX_TCL_EXTRA_RTC_BYTES];
} kept;

static uint32_t kept_crc(void)
{
    return esp_rom_crc32_le(0x6b657074, (const uint8_t *)&kept.size, sizeof kept.size + kept.size);
}

dgx_tcl_status_t dgx_tcl_esp_rtc_write(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    if (data.len > sizeof kept.data) return extra_error(call, ESP_ERR_INVALID_SIZE);
    kept.size = data.len;
    if (data.len) memcpy(kept.data, data.data, data.len);
    kept.crc = kept_crc();
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_esp_rtc_read(dgx_tcl_call_t *call)
{
    if (kept.size > sizeof kept.data || kept.crc != kept_crc()) return DGX_TCL_OK;
    return dgx_tcl_return_bytes(call, kept.data, kept.size);
}
#else
dgx_tcl_status_t dgx_tcl_esp_rtc_write(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
}

dgx_tcl_status_t dgx_tcl_esp_rtc_read(dgx_tcl_call_t *call)
{
    return extra_error(call, ESP_ERR_NOT_SUPPORTED);
}
#endif

dgx_tcl_status_t dgx_tcl_extra_esp_init(dgx_tcl_t *tcl)
{
    release_pins();
    return dgx_tcl_add_commands(tcl, &dgx_tcl_esp_commands, NULL);
}
