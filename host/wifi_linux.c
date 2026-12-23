/* wifi_station on the linux target: the network of the computer stands for the Wi-Fi one. It is up already, so
 * connect() succeeds at once with any name and password, and the address is that of the computer. */
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "extra_wifi_tcl.h"

#define SSID_SIZE 32
#define PASSWORD_SIZE 64

struct dgx_tcl_wifi_station {
    bool attached;
    bool connected;
};

static atomic_bool station_in_use;

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_new(dgx_tcl_call_t *call, bool attach)
{
    if (atomic_exchange(&station_in_use, true)) return extra_error(call, ESP_ERR_INVALID_STATE);
    dgx_tcl_wifi_station_t *station = calloc(1, sizeof *station);
    if (!station) {
        atomic_store(&station_in_use, false);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    station->attached = station->connected = attach;
    return dgx_tcl_return_instance(call, station);
}

void dgx_tcl_wifi_station_free(dgx_tcl_wifi_station_t *station)
{
    free(station);
    atomic_store(&station_in_use, false);
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_scan(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self, bool hidden, int32_t limit)
{
    if (limit <= 0 || limit > UINT16_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("Wi-Fi scanning requires a script that can wait"));
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_connect(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self,
    dgx_tcl_str_t ssid, dgx_tcl_str_t password, int32_t timeout)
{
    if (!ssid.len || ssid.len > SSID_SIZE || password.len > PASSWORD_SIZE || timeout <= 0 ||
        memchr(ssid.text, '\0', ssid.len) || memchr(password.text, '\0', password.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (self->attached || self->connected) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("Wi-Fi connection requires a script that can wait"));
    self->connected = true;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_disconnect(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    if (self->attached) return extra_error(call, ESP_ERR_INVALID_STATE);
    self->connected = false;
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_connected(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    return dgx_tcl_return_bool(call, self->connected);
}

/* The address the computer reaches other networks from; its loopback one when it reaches none. */
static struct in_addr own_address(void)
{
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(9)};
    socklen_t size = sizeof address;
    struct in_addr own = {.s_addr = htonl(INADDR_LOOPBACK)};
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return own;
    /* connect() of a UDP socket only chooses the route and sends nothing; 192.0.2.1 is an address for documentation */
    address.sin_addr.s_addr = htonl(0xc0000201);
    if (connect(fd, (struct sockaddr *)&address, sizeof address) == 0 &&
        getsockname(fd, (struct sockaddr *)&address, &size) == 0) own = address.sin_addr;
    close(fd);
    return own;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_ip(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    if (!self->connected) return extra_error(call, ESP_ERR_INVALID_STATE);
    const struct in_addr address = own_address();
    char text[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &address, text, sizeof text);
    return dgx_tcl_return_str(call, text, strlen(text));
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_reason(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    return dgx_tcl_return_int(call, 0);
}

dgx_tcl_status_t dgx_tcl_extra_wifi_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_wifi_commands, NULL);
}
