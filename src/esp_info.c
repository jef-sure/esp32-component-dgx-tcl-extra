#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_private/esp_clk.h"
#include "sdkconfig.h"
#if CONFIG_SPIRAM
#include "esp_psram.h"
#endif
#include "extra_priv.h"
#include "extra_esp_tcl.h"

dgx_tcl_status_t dgx_tcl_esp_info(dgx_tcl_call_t *call)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash_size;
    esp_err_t err = esp_flash_get_size(NULL, &flash_size);
    if (err != ESP_OK) return extra_error(call, err);
    uint8_t mac[6];
    err = esp_efuse_mac_get_default(mac);
    if (err != ESP_OK) return extra_error(call, err);
    char mac_text[18];
    snprintf(mac_text, sizeof mac_text, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    size_t psram_size = 0;
#if CONFIG_SPIRAM
    if (esp_psram_is_initialized()) psram_size = esp_psram_get_size();
#endif
    const struct {
        const char *key;
        uint32_t value;
    } numbers[] = {
        {"revision", chip.revision},
        {"cores", chip.cores},
        {"cpu_mhz", esp_clk_cpu_freq() / 1000000},
        {"flash_bytes", flash_size},
        {"psram_bytes", psram_size},
        {"heap_internal_total", heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)},
        {"heap_internal_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)},
        {"psram_free", psram_size ? heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : 0},
    };
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("chip")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT(CONFIG_IDF_TARGET)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("mac")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, mac_text, strlen(mac_text)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    for (size_t i = 0; i < sizeof numbers / sizeof numbers[0]; ++i) {
        if (dgx_tcl_append_str(call, numbers[i].key, strlen(numbers[i].key)) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, numbers[i].value) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    return DGX_TCL_OK;
}

/*
 * The seconds of the date and time of the compiler, "Jan  1 2027" and "14:05:33", which name no time zone: they count
 * as local time of the program. 0 without a date, as a reproducible build has none.
 */
static int64_t built_seconds(const char *date, const char *clock)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (strlen(date) != 11 || strlen(clock) != 8) return 0;
    const char  name[4] = {date[0], date[1], date[2]};
    const char *month   = strstr(months, name);
    if (!month) return 0;
    struct tm tm = {
        .tm_year  = atoi(date + 7) - 1900,
        .tm_mon   = (month - months) / 3,
        .tm_mday  = atoi(date + 4),
        .tm_hour  = atoi(clock),
        .tm_min   = atoi(clock + 3),
        .tm_sec   = atoi(clock + 6),
        .tm_isdst = -1,
    };
    return mktime(&tm);
}

dgx_tcl_status_t dgx_tcl_esp_firmware(dgx_tcl_call_t *call)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const struct {
        const char *key, *text;
    } texts[] = {{"name", app->project_name}, {"version", app->version}, {"idf", app->idf_ver}};
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        if (dgx_tcl_append_str(call, texts[i].key, strlen(texts[i].key)) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, texts[i].text, strlen(texts[i].text)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("built")) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_append_int64(call, built_seconds(app->date, app->time));
}
