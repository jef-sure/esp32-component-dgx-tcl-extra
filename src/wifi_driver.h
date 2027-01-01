#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "esp_netif.h"
#include "esp_wifi.h"

/* The Wi-Fi driver, one for wifi_station, wifi_ap and esp_now: the first of them starts it, the last stops it, and the
 * mode follows from who is there. A class has one object, so each user is there once. */
typedef enum {
    EXTRA_WIFI_STATION = 1,
    EXTRA_WIFI_POINT = 2,
    EXTRA_WIFI_RADIO = 4 /* the radio of a station without its network interface */
} extra_wifi_user_t;

/* ESP_ERR_INVALID_STATE when the driver is that of the program, or for a station when the radio works without a network
 * interface. point and address are for EXTRA_WIFI_POINT; channel 0 in point is the one the radio is on, 1 at the start.
 * The interface lives until the last user closes, or for good when the radio is on a second chip. */
esp_err_t extra_wifi_open(extra_wifi_user_t user, wifi_config_t *point, const esp_netif_ip_info_t *address, esp_netif_t **netif);
void extra_wifi_close(extra_wifi_user_t user);
/* Whether the driver is started here, not by the program. */
bool extra_wifi_owned(void);
