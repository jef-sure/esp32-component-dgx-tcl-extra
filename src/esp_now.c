/* ESP-NOW: packets of up to 250 bytes between chips, without an access point. The callbacks come from the task of the
 * Wi-Fi driver, and there is one radio, so one object. */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "extra_esp_now_tcl.h"
#include "sdkconfig.h"
#if !CONFIG_IDF_TARGET_LINUX
#include "esp_event.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#if CONFIG_DGX_TCL_EXTRA_WIFI
#include "wifi_share.h"
#endif
#endif

#define MAC_SIZE ESP_NOW_ETH_ALEN
#define QUEUE_MAX 256

typedef struct packet {
    struct packet *next;
    uint8_t from[MAC_SIZE];
    bool broadcast;
    int8_t rssi;
    size_t size;
    uint8_t data[];
} packet_t;

/* A packet goes out after the driver has told of the one before; the script that has sent it may be gone by then. */
typedef enum {
    SEND_IDLE,
    SEND_WAITING,
    SEND_DELIVERED,
    SEND_FAILED,
    SEND_ABANDONED
} send_state_t;

struct dgx_tcl_esp_now {
    dgx_tcl_t *tcl;
    packet_t *first;
    packet_t *last;
    unsigned count;
    unsigned limit;
    unsigned lost;
    send_state_t send;
    bool notify;
    wifi_interface_t interface;
#if !CONFIG_IDF_TARGET_LINUX
#if CONFIG_DGX_TCL_EXTRA_WIFI
    dgx_tcl_wifi_station_t *station;
#endif
    bool owned;
    bool started;
#endif
    bool ready;
};

static const uint8_t everyone[MAC_SIZE] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

/* Guards the pointer and what the callbacks share with the commands. No call of ESP-NOW is made with it taken: such a
 * call may wait for the task of the driver, and that task for the lock. */
static pthread_mutex_t radio_lock = PTHREAD_MUTEX_INITIALIZER;
static dgx_tcl_esp_now_t *radio;
static bool radio_taken; /* only constructors and the end of an object look at it, under the lock */

static dgx_tcl_status_t radio_error(dgx_tcl_call_t *call, esp_err_t err)
{
#if CONFIG_IDF_TARGET_LINUX
    /* esp_err_to_name() has no names of ESP-NOW there */
    const char *name = err == ESP_ERR_ESPNOW_NOT_FOUND ? "ESP_ERR_ESPNOW_NOT_FOUND" :
        err == ESP_ERR_ESPNOW_EXIST ? "ESP_ERR_ESPNOW_EXIST" : err == ESP_ERR_ESPNOW_FULL ? "ESP_ERR_ESPNOW_FULL" : NULL;
    if (name) return dgx_tcl_error_code(call, NULL, "ESP_ERR", name, err);
#endif
    return extra_error(call, err);
}

/* ---- What the driver tells ---- */

static void received(const esp_now_recv_info_t *info, const uint8_t *data, int size)
{
    packet_t *packet = malloc(sizeof *packet + size);
    pthread_mutex_lock(&radio_lock);
    if (!radio || !packet || radio->count >= radio->limit) {
        if (radio) ++radio->lost;
        pthread_mutex_unlock(&radio_lock);
        free(packet);
        return;
    }
    packet->next = NULL;
    memcpy(packet->from, info->src_addr, MAC_SIZE);
    packet->broadcast = !memcmp(info->des_addr, everyone, MAC_SIZE);
    packet->rssi = info->rx_ctrl->rssi;
    packet->size = size;
    memcpy(packet->data, data, size);
    if (radio->last) radio->last->next = packet;
    else radio->first = packet;
    radio->last = packet;
    ++radio->count;
    if (radio->notify) {
        char count[12];
        const size_t length = snprintf(count, sizeof count, "%u", radio->count);
        const char *text = count;
        dgx_tcl_method_post(radio->tcl, radio, "on_packet", &text, &length, 1);
    }
    pthread_mutex_unlock(&radio_lock);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
static void sent(const esp_now_send_info_t *info, esp_now_send_status_t status)
#else
static void sent(const uint8_t *mac, esp_now_send_status_t status)
#endif
{
    pthread_mutex_lock(&radio_lock);
    if (radio && radio->send == SEND_ABANDONED) radio->send = SEND_IDLE;
    else if (radio && radio->send == SEND_WAITING) radio->send = status == ESP_NOW_SEND_SUCCESS ? SEND_DELIVERED : SEND_FAILED;
    pthread_mutex_unlock(&radio_lock);
}

/* ---- The Wi-Fi driver under it ---- */

#if CONFIG_IDF_TARGET_LINUX
static esp_err_t open_driver(dgx_tcl_esp_now_t *self, int channel)
{
    return ESP_OK;
}

static void close_driver(dgx_tcl_esp_now_t *self)
{
}
#else
static void log_cleanup(esp_err_t err)
{
    if (err != ESP_OK) ESP_LOGE("tcl_esp_now", "cleanup: %s", esp_err_to_name(err));
}

static esp_err_t start_driver(dgx_tcl_esp_now_t *self)
{
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&config);
    if (err != ESP_OK) return err;
    self->owned = true;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_start();
    self->started = err == ESP_OK;
    return err;
}

/* The radio has one channel, that of the access point the station is connected to. */
static esp_err_t set_channel(int channel)
{
    uint8_t current;
    wifi_second_chan_t second;
    esp_err_t err = esp_wifi_get_channel(&current, &second);
    if (err != ESP_OK || current == channel) return err;
    wifi_ap_record_t point;
    if (esp_wifi_sta_get_ap_info(&point) == ESP_OK) return ESP_ERR_INVALID_STATE;
    return esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}

static esp_err_t open_driver(dgx_tcl_esp_now_t *self, int channel)
{
#if CONFIG_DGX_TCL_EXTRA_WIFI
    self->station = extra_wifi_station_share();
#endif
    wifi_mode_t mode = WIFI_MODE_STA;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (err == ESP_ERR_WIFI_NOT_INIT) err = start_driver(self);
    if (err != ESP_OK) return err;
    if (mode == WIFI_MODE_NULL) return ESP_ERR_INVALID_STATE;
    self->interface = mode == WIFI_MODE_AP ? WIFI_IF_AP : WIFI_IF_STA;
    if (channel) err = set_channel(channel);
    return err;
}

static void close_driver(dgx_tcl_esp_now_t *self)
{
    if (self->started) log_cleanup(esp_wifi_stop());
    if (self->owned) log_cleanup(esp_wifi_deinit());
#if CONFIG_DGX_TCL_EXTRA_WIFI
    if (self->station) dgx_tcl_wifi_station_free(self->station);
#endif
}
#endif

/* ---- The object ---- */

void dgx_tcl_esp_now_free(dgx_tcl_esp_now_t *self)
{
    pthread_mutex_lock(&radio_lock);
    radio = NULL;
    pthread_mutex_unlock(&radio_lock);
    if (self->ready) {
        esp_now_unregister_recv_cb();
        esp_now_unregister_send_cb();
        esp_now_deinit();
    }
    close_driver(self);
    while (self->first) {
        packet_t *packet = self->first;
        self->first = packet->next;
        free(packet);
    }
    free(self);
    pthread_mutex_lock(&radio_lock);
    radio_taken = false;
    pthread_mutex_unlock(&radio_lock);
}

static esp_err_t add_peer(dgx_tcl_esp_now_t *self, const uint8_t *mac, dgx_tcl_bytes_t key)
{
    esp_now_peer_info_t peer = {.ifidx = self->interface, .encrypt = key.len != 0};
    memcpy(peer.peer_addr, mac, MAC_SIZE);
    if (key.len) memcpy(peer.lmk, key.data, key.len);
    return esp_now_add_peer(&peer);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_new(dgx_tcl_call_t *call, int32_t channel, int32_t queue, bool notify)
{
    if (channel < 0 || channel > UINT8_MAX || queue <= 0 || queue > QUEUE_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_esp_now_t *self = calloc(1, sizeof *self);
    if (!self) return extra_error(call, ESP_ERR_NO_MEM);
    pthread_mutex_lock(&radio_lock);
    const bool taken = radio_taken;
    radio_taken = true;
    pthread_mutex_unlock(&radio_lock);
    if (taken) {
        free(self);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    self->tcl = call->tcl;
    self->limit = queue;
    self->notify = notify;
    esp_err_t err = open_driver(self, channel);
    if (err == ESP_OK) err = esp_now_init();
    if (err == ESP_OK) {
        self->ready = true;
        err = add_peer(self, everyone, (dgx_tcl_bytes_t){0});
    }
    if (err == ESP_OK) {
        pthread_mutex_lock(&radio_lock);
        radio = self;
        pthread_mutex_unlock(&radio_lock);
        err = esp_now_register_recv_cb(received);
    }
    if (err == ESP_OK) err = esp_now_register_send_cb(sent);
    if (err != ESP_OK) {
        dgx_tcl_esp_now_free(self);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, self);
}

static bool read_mac(dgx_tcl_str_t text, uint8_t *mac)
{
    if (text.len != MAC_SIZE * 3 - 1) return false;
    for (int i = 0; i < MAC_SIZE * 3 - 1; ++i) {
        const char c = text.text[i];
        if (i % 3 == 2) {
            if (c != ':') return false;
            continue;
        }
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return false;
        mac[i / 3] = (uint8_t)(i % 3 ? mac[i / 3] | digit : digit << 4);
    }
    return true;
}

static size_t write_mac(const uint8_t *mac, char text[18])
{
    return snprintf(text, 18, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_mac(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self)
{
    uint8_t mac[MAC_SIZE];
    esp_err_t err = esp_wifi_get_mac(self->interface, mac);
    if (err != ESP_OK) return extra_error(call, err);
    char text[18];
    const size_t size = write_mac(mac, text);
    return dgx_tcl_return_str(call, text, size);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_channel(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self)
{
    uint8_t channel;
    wifi_second_chan_t second;
    esp_err_t err = esp_wifi_get_channel(&channel, &second);
    return err == ESP_OK ? dgx_tcl_return_int(call, channel) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_add_peer(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self, dgx_tcl_str_t mac, dgx_tcl_bytes_t key)
{
    uint8_t address[MAC_SIZE];
    if (!read_mac(mac, address) || (key.len && key.len != ESP_NOW_KEY_LEN)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = add_peer(self, address, key);
    return err == ESP_OK ? DGX_TCL_OK : radio_error(call, err);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_remove_peer(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self, dgx_tcl_str_t mac)
{
    uint8_t address[MAC_SIZE];
    if (!read_mac(mac, address)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = esp_now_del_peer(address);
    return err == ESP_OK ? DGX_TCL_OK : radio_error(call, err);
}

typedef struct {
    int64_t deadline;
    bool sent;
} send_t;

static dgx_tcl_status_t finish_send(dgx_tcl_call_t *call, dgx_tcl_status_t status)
{
    free((void *)call->state);
    call->state = 0;
    return status;
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_send(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self, dgx_tcl_str_t mac, dgx_tcl_bytes_t data,
    int32_t timeout)
{
    send_t *state = (send_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (self && state && state->sent) {
            pthread_mutex_lock(&radio_lock);
            self->send = self->send == SEND_WAITING ? SEND_ABANDONED : SEND_IDLE;
            pthread_mutex_unlock(&radio_lock);
        }
        return finish_send(call, DGX_TCL_OK);
    }
    if (!self) return finish_send(call, extra_error(call, ESP_ERR_INVALID_STATE));
    uint8_t address[MAC_SIZE];
    if (!call->entry) {
        if (!read_mac(mac, address) || !data.len || data.len > ESP_NOW_MAX_DATA_LEN || timeout <= 0) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("ESP-NOW send requires a script that can wait"));
        state = calloc(1, sizeof *state);
        if (!state) return extra_error(call, ESP_ERR_NO_MEM);
        state->deadline = esp_timer_get_time() + (int64_t)timeout * 1000;
        call->state = (uintptr_t)state;
    }
    if (!state->sent) {
        pthread_mutex_lock(&radio_lock);
        const bool mine = self->send == SEND_IDLE;
        if (mine) self->send = SEND_WAITING;
        pthread_mutex_unlock(&radio_lock);
        if (mine) {
            read_mac(mac, address);
            esp_err_t err = esp_now_send(address, data.data, data.len);
            if (err != ESP_OK) {
                pthread_mutex_lock(&radio_lock);
                self->send = SEND_IDLE;
                pthread_mutex_unlock(&radio_lock);
                return finish_send(call, radio_error(call, err));
            }
            state->sent = true;
        }
    }
    const bool late = esp_timer_get_time() >= state->deadline;
    bool over = false, delivered = false;
    pthread_mutex_lock(&radio_lock);
    if (state->sent) {
        delivered = self->send == SEND_DELIVERED;
        over = delivered || self->send == SEND_FAILED;
        if (over) self->send = SEND_IDLE;
        else if (late) self->send = SEND_ABANDONED;
    }
    pthread_mutex_unlock(&radio_lock);
    if (over) return finish_send(call, dgx_tcl_return_bool(call, delivered));
    return late ? finish_send(call, extra_error(call, ESP_ERR_TIMEOUT)) : dgx_tcl_wait_ms(call, 1);
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_receive(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (call->entry != DGX_TCL_ENTRY_CANCEL && !self) status = extra_error(call, ESP_ERR_INVALID_STATE);
    else if (call->entry != DGX_TCL_ENTRY_CANCEL) {
        if (!call->entry) {
            if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
            if (timeout && call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("ESP-NOW receive requires a script that can wait"));
        }
        pthread_mutex_lock(&radio_lock);
        packet_t *packet = self->first;
        if (packet) {
            self->first = packet->next;
            if (!self->first) self->last = NULL;
            --self->count;
        }
        pthread_mutex_unlock(&radio_lock);
        if (packet) {
            char from[18];
            const size_t size = write_mac(packet->from, from);
            if (dgx_tcl_append_str(call, DGX_TCL_LIT("from")) != DGX_TCL_OK || dgx_tcl_append_str(call, from, size) != DGX_TCL_OK ||
                dgx_tcl_append_str(call, DGX_TCL_LIT("broadcast")) != DGX_TCL_OK ||
                dgx_tcl_append_int(call, packet->broadcast) != DGX_TCL_OK ||
                dgx_tcl_append_str(call, DGX_TCL_LIT("rssi")) != DGX_TCL_OK || dgx_tcl_append_int(call, packet->rssi) != DGX_TCL_OK ||
                dgx_tcl_append_str(call, DGX_TCL_LIT("data")) != DGX_TCL_OK ||
                dgx_tcl_append_bytes(call, packet->data, packet->size) != DGX_TCL_OK) status = DGX_TCL_ERROR;
            free(packet);
        } else if (timeout) {
            if (!deadline) {
                deadline = malloc(sizeof *deadline);
                if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
                *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
                call->state = (uintptr_t)deadline;
            }
            if (esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 1);
        }
    }
    free(deadline);
    call->state = 0;
    return status;
}

dgx_tcl_status_t dgx_tcl_esp_now_esp_now_lost(dgx_tcl_call_t *call, dgx_tcl_esp_now_t *self)
{
    pthread_mutex_lock(&radio_lock);
    const unsigned lost = self->lost;
    pthread_mutex_unlock(&radio_lock);
    return dgx_tcl_return_int(call, lost);
}

dgx_tcl_status_t dgx_tcl_extra_esp_now_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_esp_now_commands, NULL);
}
