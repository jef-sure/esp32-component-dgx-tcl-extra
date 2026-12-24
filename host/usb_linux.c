#include <stdatomic.h>

#include "class/hid/hid_device.h"
#include "tinyusb.h"
#include "unconnected.h"

static atomic_bool installed;

esp_err_t tinyusb_driver_install(const tinyusb_config_t *config)
{
    if (atomic_exchange(&installed, true)) return ESP_ERR_INVALID_STATE;
    UNCONNECTED("no computer is connected to the USB keyboard");
    return ESP_OK;
}

esp_err_t tinyusb_driver_uninstall(void)
{
    return atomic_exchange(&installed, false) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

bool tud_inited(void)
{
    return atomic_load(&installed);
}

bool tud_hid_ready(void)
{
    return false;
}

bool tud_hid_keyboard_report(uint8_t report_id, uint8_t modifiers, const uint8_t keys[6])
{
    return false;
}
