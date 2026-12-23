#pragma once
/* esp_netif.h for the linux target: the network of the computer is up before the program. */
#include "esp_err.h"
#include "network_linux.h"

static inline esp_err_t esp_netif_init(void)
{
    return host_network_init();
}
