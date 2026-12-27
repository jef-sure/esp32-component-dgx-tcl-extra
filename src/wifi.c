#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "io.h"
#include "extra_wifi_tcl.h"
#include "wifi_share.h"

struct dgx_tcl_wifi_station {
    esp_netif_t *netif;
    extra_io_worker_t *worker;
    esp_event_handler_instance_t wifi_handler;
    esp_event_handler_instance_t ip_handler;
    esp_event_handler_instance_t start_handler;
    SemaphoreHandle_t ready;
    atomic_uint refs;
    atomic_bool busy;
    atomic_bool got_ip;
    atomic_int reason;
    bool owned;
    bool started;
    bool attached;
};

static pthread_mutex_t wifi_lock = PTHREAD_MUTEX_INITIALIZER;
static bool station_in_use;
static dgx_tcl_wifi_station_t *open_one;

static void wifi_started(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    dgx_tcl_wifi_station_t *station = arg;
    xSemaphoreGive(station->ready);
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    dgx_tcl_wifi_station_t *station = arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        atomic_store(&station->got_ip, false);
        atomic_store(&station->reason, event->reason);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        if (event->esp_netif == station->netif) atomic_store(&station->got_ip, true);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        atomic_store(&station->got_ip, false);
    }
}

static void log_cleanup(esp_err_t err)
{
    if (err != ESP_OK) ESP_LOGE("tcl_wifi", "cleanup: %s", esp_err_to_name(err));
}

static void close_station(dgx_tcl_wifi_station_t *station)
{
    if (station->started) log_cleanup(esp_wifi_stop());
    if (station->ip_handler)
        log_cleanup(esp_event_handler_instance_unregister(IP_EVENT, ESP_EVENT_ANY_ID, station->ip_handler));
    if (station->wifi_handler)
        log_cleanup(esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, station->wifi_handler));
    if (station->start_handler)
        log_cleanup(esp_event_handler_instance_unregister(WIFI_EVENT, WIFI_EVENT_STA_START, station->start_handler));
    if (station->ready) vSemaphoreDelete(station->ready);
    if (station->owned) {
        log_cleanup(esp_wifi_deinit());
        if (station->netif) {
            if (station->attached) esp_netif_destroy_default_wifi(station->netif);
            else esp_netif_destroy(station->netif);
        }
    }
    if (station->worker) extra_io_release(station->worker);
    station_in_use = false;
    open_one = NULL;
    free(station);
}

void dgx_tcl_wifi_station_free(dgx_tcl_wifi_station_t *station)
{
    if (atomic_fetch_sub(&station->refs, 1) != 1) return;
    pthread_mutex_lock(&wifi_lock);
    close_station(station);
    pthread_mutex_unlock(&wifi_lock);
}

dgx_tcl_wifi_station_t *extra_wifi_station_share(void)
{
    pthread_mutex_lock(&wifi_lock);
    dgx_tcl_wifi_station_t *station = open_one;
    /* none left: its last user is closing it and waits for the lock */
    unsigned refs = station ? atomic_load(&station->refs) : 0;
    while (refs && !atomic_compare_exchange_weak(&station->refs, &refs, refs + 1)) {
    }
    pthread_mutex_unlock(&wifi_lock);
    return refs ? station : NULL;
}

static esp_err_t open_station(dgx_tcl_wifi_station_t *station, bool attach)
{
    wifi_mode_t mode;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (attach) {
        if (err != ESP_OK) return err;
        if (mode != WIFI_MODE_STA && mode != WIFI_MODE_APSTA) return ESP_ERR_INVALID_STATE;
        station->netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        return station->netif ? ESP_OK : ESP_ERR_NOT_FOUND;
    }
    if (err == ESP_OK) return ESP_ERR_INVALID_STATE;
    if (err != ESP_ERR_WIFI_NOT_INIT) return err;
    err = nvs_flash_init();
    if (err != ESP_OK) return err;
    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    wifi_init_config_t wifi_config = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wifi_config);
    if (err != ESP_OK) return err;
    station->owned = true;
    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_WIFI_STA();
    station->netif = esp_netif_new(&netif_config);
    if (!station->netif) return ESP_ERR_NO_MEM;
    err = esp_netif_attach_wifi_station(station->netif);
    if (err != ESP_OK) return err;
    station->attached = true;
    err = esp_wifi_set_default_wifi_sta_handlers();
    if (err != ESP_OK) return err;
    station->ready = xSemaphoreCreateBinary();
    if (!station->ready) return ESP_ERR_NO_MEM;
    err = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_START,
        wifi_started, station, &station->start_handler);
    if (err != ESP_OK) return err;
    err = esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED,
        wifi_event, station, &station->wifi_handler);
    if (err != ESP_OK) return err;
    err = esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, wifi_event, station, &station->ip_handler);
    if (err != ESP_OK) return err;
    err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err == ESP_OK) {
        station->started = true;
        /* The default STA_START handler must finish configuring the netif
         * before the station can be destroyed or used by the script. */
        if (xSemaphoreTake(station->ready, pdMS_TO_TICKS(1000)) != pdTRUE) err = ESP_ERR_TIMEOUT;
    }
    return err;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_new(dgx_tcl_call_t *call, bool attach)
{
    pthread_mutex_lock(&wifi_lock);
    if (station_in_use) {
        pthread_mutex_unlock(&wifi_lock);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    dgx_tcl_wifi_station_t *station = calloc(1, sizeof *station);
    if (!station) {
        pthread_mutex_unlock(&wifi_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    station_in_use = true;
    atomic_init(&station->refs, 1);
    atomic_init(&station->busy, false);
    atomic_init(&station->got_ip, false);
    atomic_init(&station->reason, 0);
    esp_err_t err = open_station(station, attach);
    if (err == ESP_OK) {
        station->worker = extra_io_acquire_network();
        if (!station->worker) err = ESP_ERR_NO_MEM;
    }
    if (err == ESP_OK) open_one = station;
    else close_station(station);
    pthread_mutex_unlock(&wifi_lock);
    return err == ESP_OK ? dgx_tcl_return_instance(call, station) : extra_error(call, err);
}

static void release_station_job(void *object)
{
    dgx_tcl_wifi_station_t *station = object;
    atomic_store(&station->busy, false);
    dgx_tcl_wifi_station_free(station);
}

static dgx_tcl_status_t submit(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *station, extra_io_job_t *job)
{
    job->object = station;
    job->release = release_station_job;
    atomic_fetch_add(&station->refs, 1);
    atomic_store(&station->busy, true);
    return extra_io_submit(call, station->worker, job);
}

static esp_err_t run_scan(extra_io_job_t *job)
{
    const wifi_scan_config_t config = {.show_hidden = job->value};
    esp_err_t err = esp_wifi_scan_start(&config, true);
    if (err != ESP_OK) {
        if (err == ESP_ERR_WIFI_TIMEOUT) {
            esp_wifi_scan_stop();
            esp_wifi_clear_ap_list();
        }
        return err;
    }
    uint16_t count = 0;
    err = esp_wifi_scan_get_ap_num(&count);
    if (count > job->argument) count = job->argument;
    if (err == ESP_OK && count) err = esp_wifi_scan_get_ap_records(&count, (wifi_ap_record_t *)extra_io_output(job));
    if (err != ESP_OK || !count) esp_wifi_clear_ap_list();
    job->output_size = count * sizeof(wifi_ap_record_t);
    return err;
}

static const char *auth_name(wifi_auth_mode_t auth)
{
    switch (auth) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA2_PSK: return "wpa2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "wpa_wpa2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "enterprise";
    case WIFI_AUTH_WPA3_PSK: return "wpa3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa2_wpa3";
    case WIFI_AUTH_OWE: return "owe";
    default: return "other";
    }
}

static dgx_tcl_status_t scan_result(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    const wifi_ap_record_t *records = (const wifi_ap_record_t *)extra_io_output(job);
    size_t count = job->output_size / sizeof *records;
    for (size_t i = 0; i < count; ++i) {
        const wifi_ap_record_t *ap = &records[i];
        const char *auth = auth_name(ap->authmode);
        if (dgx_tcl_append_str(call, (const char *)ap->ssid, strnlen((const char *)ap->ssid, sizeof ap->ssid)) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, ap->rssi) != DGX_TCL_OK ||
            dgx_tcl_append_int(call, ap->primary) != DGX_TCL_OK ||
            dgx_tcl_append_str(call, auth, strlen(auth)) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_scan(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self, bool hidden, int32_t limit)
{
    if (call->entry) return extra_io_resume(call);
    if (limit <= 0 || limit > UINT16_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("Wi-Fi scanning requires a script that can wait"));
    extra_io_job_t *job = extra_io_job_new(NULL, 0, (size_t)limit * sizeof(wifi_ap_record_t));
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_scan;
    job->result = scan_result;
    job->argument = limit;
    job->value = hidden;
    return submit(call, self, job);
}

static esp_err_t station_ip(dgx_tcl_wifi_station_t *station, esp_netif_ip_info_t *info)
{
    if (station->owned && !atomic_load(&station->got_ip)) return ESP_ERR_INVALID_STATE;
    wifi_ap_record_t ap;
    esp_err_t err = esp_wifi_sta_get_ap_info(&ap);
    if (err != ESP_OK) return err;
    if (!esp_netif_is_netif_up(station->netif)) return ESP_ERR_INVALID_STATE;
    err = esp_netif_get_ip_info(station->netif, info);
    if (err == ESP_OK && !info->ip.addr) err = ESP_ERR_INVALID_STATE;
    return err;
}

static esp_err_t run_connect(extra_io_job_t *job)
{
    dgx_tcl_wifi_station_t *station = job->object;
    wifi_config_t config;
    memcpy(&config, job->data, sizeof config);
    if (atomic_load(&job->cancelled)) return ESP_ERR_INVALID_STATE;
    atomic_store(&station->got_ip, false);
    atomic_store(&station->reason, 0);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (err == ESP_OK) err = esp_wifi_connect();
    if (err != ESP_OK) return err;
    int64_t deadline = esp_timer_get_time() + (int64_t)job->timeout * 1000;
    esp_netif_ip_info_t info;
    while (!atomic_load(&job->cancelled) && esp_timer_get_time() < deadline) {
        if (station_ip(station, &info) == ESP_OK) return ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(50) ? pdMS_TO_TICKS(50) : 1);
    }
    esp_wifi_disconnect();
    atomic_store(&station->got_ip, false);
    return ESP_ERR_TIMEOUT;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_connect(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self,
    dgx_tcl_str_t ssid, dgx_tcl_str_t password, int32_t timeout)
{
    if (call->entry) return extra_io_resume(call);
    wifi_config_t config = {0};
    if (!ssid.len || ssid.len > sizeof config.sta.ssid || password.len > sizeof config.sta.password || timeout <= 0 ||
        memchr(ssid.text, '\0', ssid.len) || memchr(password.text, '\0', password.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!self->owned || atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("Wi-Fi connection requires a script that can wait"));
    memcpy(config.sta.ssid, ssid.text, ssid.len);
    memcpy(config.sta.password, password.text, password.len);
    /* A network can be advertised by several access points. Consider all
     * channels and let the driver retry before moving to the next AP. */
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    config.sta.failure_retry_cnt = 1;
    extra_io_job_t *job = extra_io_job_new((const uint8_t *)&config, sizeof config, 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    job->run = run_connect;
    job->timeout = timeout;
    return submit(call, self, job);
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_disconnect(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    if (!self->owned || atomic_load(&self->busy)) return extra_error(call, ESP_ERR_INVALID_STATE);
    esp_err_t err = esp_wifi_disconnect();
    if (err != ESP_OK) return extra_error(call, err);
    atomic_store(&self->got_ip, false);
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_connected(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    esp_netif_ip_info_t info;
    return dgx_tcl_return_bool(call, station_ip(self, &info) == ESP_OK);
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_ip(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    esp_netif_ip_info_t info;
    esp_err_t err = station_ip(self, &info);
    if (err != ESP_OK) return extra_error(call, err);
    char text[16];
    esp_ip4addr_ntoa(&info.ip, text, sizeof text);
    return dgx_tcl_return_str(call, text, strlen(text));
}

dgx_tcl_status_t dgx_tcl_wifi_wifi_station_reason(dgx_tcl_call_t *call, dgx_tcl_wifi_station_t *self)
{
    return dgx_tcl_return_int(call, atomic_load(&self->reason));
}

dgx_tcl_status_t dgx_tcl_extra_wifi_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_wifi_commands, NULL);
}
