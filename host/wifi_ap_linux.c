/* wifi_ap on the linux target: the network of the computer stands for that of the access point. The options are checked
 * as on a chip, the address is that of the computer, and no client joins. */
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>

#include "extra_wifi_ap_tcl.h"
#include "network_linux.h"
#include "wifi_ap_options.h"

#define MAX_CLIENTS 15

struct dgx_tcl_wifi_ap {
    int channel;
};

static atomic_bool point_in_use;

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_new(dgx_tcl_call_t *call, dgx_tcl_str_t ssid, dgx_tcl_str_t password, int32_t channel,
    dgx_tcl_str_t address, int32_t max_clients, bool hidden, bool attach, bool notify)
{
    uint8_t part[4];
    const bool valid = attach ? !ssid.len && !password.len :
        wifi_ap_names_valid(ssid, password) && channel >= 0 && channel <= 14 && max_clients > 0 && max_clients <= MAX_CLIENTS &&
        wifi_ap_read_address(address, part);
    if (!valid) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_exchange(&point_in_use, true)) return extra_error(call, ESP_ERR_INVALID_STATE);
    dgx_tcl_wifi_ap_t *self = calloc(1, sizeof *self);
    if (!self) {
        atomic_store(&point_in_use, false);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    self->channel = attach || !channel ? 1 : channel;
    return dgx_tcl_return_instance(call, self);
}

void dgx_tcl_wifi_ap_free(dgx_tcl_wifi_ap_t *self)
{
    free(self);
    atomic_store(&point_in_use, false);
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_ip(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    const struct in_addr address = host_own_address();
    char text[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &address, text, sizeof text);
    return dgx_tcl_return_str(call, text, strlen(text));
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_channel(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    return dgx_tcl_return_int(call, self->channel);
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_clients(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_extra_wifi_ap_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_wifi_ap_commands, NULL);
}
