#pragma once

#include <stdio.h>
#include <string.h>

#include "extra_priv.h"

#define WIFI_AP_SSID_MAX 32
#define WIFI_AP_PASSWORD_MIN 8
#define WIFI_AP_PASSWORD_MAX 63

/* The name and the password of an access point; an empty password makes an open network, one too short is an error. */
static inline bool wifi_ap_names_valid(dgx_tcl_str_t ssid, dgx_tcl_str_t password)
{
    return ssid.len && ssid.len <= WIFI_AP_SSID_MAX && !memchr(ssid.text, '\0', ssid.len) &&
        (!password.len || (password.len >= WIFI_AP_PASSWORD_MIN && password.len <= WIFI_AP_PASSWORD_MAX &&
                           !memchr(password.text, '\0', password.len)));
}

/* Four numbers, as -address gives them: an address a host can have in a network of 255.255.255.0. */
static inline bool wifi_ap_read_address(dgx_tcl_str_t text, uint8_t address[4])
{
    char buffer[16];
    unsigned part[4];
    int end = 0;
    if (text.len >= sizeof buffer) return false;
    memcpy(buffer, text.text, text.len);
    buffer[text.len] = '\0';
    if (strspn(buffer, "0123456789.") != text.len ||
        sscanf(buffer, "%u.%u.%u.%u%n", &part[0], &part[1], &part[2], &part[3], &end) != 4 || end != (int)text.len) return false;
    for (int i = 0; i < 4; ++i) {
        if (part[i] > 255) return false;
        address[i] = (uint8_t)part[i];
    }
    return part[0] && part[0] < 224 && part[0] != 127 && part[3] && part[3] < 255;
}
