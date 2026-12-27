#pragma once

#include "extra_priv.h"

/* The wifi_station that has started the Wi-Fi driver, or uses that of the program, for another user of the radio: the
 * driver works until dgx_tcl_wifi_station_free() of the last of them. NULL when there is none. */
dgx_tcl_wifi_station_t *extra_wifi_station_share(void);
