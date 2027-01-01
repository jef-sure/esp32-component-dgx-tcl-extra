/* The access point of the chip. The driver and the network interface are of wifi_driver.c, or of the program. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_wifi_ap_get_sta_list.h"
#include "extra_wifi_ap_tcl.h"
#include "wifi_ap_options.h"
#include "wifi_driver.h"

#define MAC_TEXT_SIZE 18

struct dgx_tcl_wifi_ap {
    dgx_tcl_t *tcl;
    esp_netif_t *netif;
    esp_event_handler_instance_t joined;
    esp_event_handler_instance_t left;
    bool owned;
};

static pthread_mutex_t point_lock = PTHREAD_MUTEX_INITIALIZER;
static bool point_in_use;

static size_t write_mac(const uint8_t *mac, char text[MAC_TEXT_SIZE])
{
    return snprintf(text, MAC_TEXT_SIZE, MACSTR, MAC2STR(mac));
}

static void client_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    dgx_tcl_wifi_ap_t *self = arg;
    const bool joined = id == WIFI_EVENT_AP_STACONNECTED;
    const uint8_t *mac = joined ? ((const wifi_event_ap_staconnected_t *)data)->mac : ((const wifi_event_ap_stadisconnected_t *)data)->mac;
    char buffer[MAC_TEXT_SIZE];
    const size_t size = write_mac(mac, buffer);
    const char *text = buffer;
    dgx_tcl_method_post(self->tcl, self, joined ? "on_join" : "on_leave", &text, &size, 1);
}

static void log_cleanup(esp_err_t err)
{
    if (err != ESP_OK) ESP_LOGE("tcl_wifi_ap", "cleanup: %s", esp_err_to_name(err));
}

void dgx_tcl_wifi_ap_free(dgx_tcl_wifi_ap_t *self)
{
    if (self->joined) log_cleanup(esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, self->joined));
    if (self->left) log_cleanup(esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, self->left));
    if (self->owned) extra_wifi_close(EXTRA_WIFI_POINT);
    free(self);
    pthread_mutex_lock(&point_lock);
    point_in_use = false;
    pthread_mutex_unlock(&point_lock);
}

static esp_err_t attach_point(dgx_tcl_wifi_ap_t *self)
{
    wifi_mode_t mode;
    if (extra_wifi_owned()) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (err != ESP_OK) return err;
    if (mode != WIFI_MODE_AP && mode != WIFI_MODE_APSTA) return ESP_ERR_INVALID_STATE;
    self->netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    return self->netif ? ESP_OK : ESP_ERR_NOT_FOUND;
}

static esp_err_t register_events(dgx_tcl_wifi_ap_t *self)
{
    esp_err_t err = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, client_event, self, &self->joined);
    if (err != ESP_OK) return err;
    return esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, client_event, self, &self->left);
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_new(dgx_tcl_call_t *call, dgx_tcl_str_t ssid, dgx_tcl_str_t password, int32_t channel,
    dgx_tcl_str_t address, int32_t max_clients, bool hidden, bool attach, bool notify)
{
    wifi_config_t config = {.ap = {.ssid_hidden = hidden, .authmode = WIFI_AUTH_OPEN}};
    esp_netif_ip_info_t info = {.netmask.addr = ESP_IP4TOADDR(255, 255, 255, 0)};
    if (attach) {
        if (ssid.len || password.len) return extra_error(call, ESP_ERR_INVALID_ARG);
    } else {
        uint8_t part[4];
        if (!wifi_ap_names_valid(ssid, password) || channel < 0 || channel > 14 || max_clients <= 0 ||
            max_clients > ESP_WIFI_MAX_CONN_NUM || !wifi_ap_read_address(address, part)) return extra_error(call, ESP_ERR_INVALID_ARG);
        memcpy(&info.ip, part, sizeof info.ip);
        info.gw = info.ip;
        memcpy(config.ap.ssid, ssid.text, ssid.len);
        config.ap.ssid_len = ssid.len;
        config.ap.channel = channel;
        config.ap.max_connection = max_clients;
        if (password.len) {
            memcpy(config.ap.password, password.text, password.len);
            config.ap.authmode = WIFI_AUTH_WPA2_PSK;
        }
    }
    dgx_tcl_wifi_ap_t *self = calloc(1, sizeof *self);
    if (!self) return extra_error(call, ESP_ERR_NO_MEM);
    pthread_mutex_lock(&point_lock);
    const bool taken = point_in_use;
    point_in_use = true;
    pthread_mutex_unlock(&point_lock);
    if (taken) {
        free(self);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    self->tcl = call->tcl;
    esp_err_t err;
    if (attach) {
        err = attach_point(self);
    } else {
        err = extra_wifi_open(EXTRA_WIFI_POINT, &config, &info, &self->netif);
        self->owned = err == ESP_OK;
    }
    if (err == ESP_OK && notify) err = register_events(self);
    if (err != ESP_OK) {
        dgx_tcl_wifi_ap_free(self);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, self);
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_ip(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    esp_netif_ip_info_t info;
    esp_err_t err = esp_netif_get_ip_info(self->netif, &info);
    if (err != ESP_OK) return extra_error(call, err);
    char text[16];
    esp_ip4addr_ntoa(&info.ip, text, sizeof text);
    return dgx_tcl_return_str(call, text, strlen(text));
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_channel(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    uint8_t channel;
    wifi_second_chan_t second;
    esp_err_t err = esp_wifi_get_channel(&channel, &second);
    return err == ESP_OK ? dgx_tcl_return_int(call, channel) : extra_error(call, err);
}

typedef struct {
    wifi_sta_list_t radio;
    wifi_sta_mac_ip_list_t network;
} clients_t;

static dgx_tcl_status_t append_clients(dgx_tcl_call_t *call, const clients_t *clients)
{
    for (int i = 0; i < clients->radio.num; ++i) {
        char mac[MAC_TEXT_SIZE], ip[16] = "";
        const size_t size = write_mac(clients->radio.sta[i].mac, mac);
        if (i < clients->network.num && clients->network.sta[i].ip.addr) esp_ip4addr_ntoa(&clients->network.sta[i].ip, ip, sizeof ip);
        if (dgx_tcl_append_str(call, mac, size) != DGX_TCL_OK || dgx_tcl_append_str(call, ip, strlen(ip)) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, clients->radio.sta[i].rssi) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_ap_wifi_ap_clients(dgx_tcl_call_t *call, dgx_tcl_wifi_ap_t *self)
{
    clients_t *clients = calloc(1, sizeof *clients);
    if (!clients) return extra_error(call, ESP_ERR_NO_MEM);
    esp_err_t err = esp_wifi_ap_get_sta_list(&clients->radio);
    if (err == ESP_OK) err = esp_wifi_ap_get_sta_list_with_ip(&clients->radio, &clients->network);
    const dgx_tcl_status_t status = err == ESP_OK ? append_clients(call, clients) : extra_error(call, err);
    free(clients);
    return status;
}

dgx_tcl_status_t dgx_tcl_extra_wifi_ap_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_wifi_ap_commands, NULL);
}
