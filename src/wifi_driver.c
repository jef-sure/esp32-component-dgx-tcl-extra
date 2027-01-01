#include "wifi_driver.h"

#include <pthread.h>

#include "dhcpserver/dhcpserver.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"

#define EVENT_MS 1000
#define PASSED (1 << 2) /* beside the bits of wifi_mode_t */

ESP_EVENT_DEFINE_BASE(EXTRA_WIFI_EVENT);

/* On a second chip the driver is only stopped and keeps its interfaces: up to 3.0 the firmware of esp_hosted does not
 * start it again after esp_wifi_deinit(), though esp_wifi_init() succeeds. */
#if CONFIG_ESP_WIFI_REMOTE_ENABLED
#define KEPT 1
#else
#define KEPT 0
#endif

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned users;
static bool owned;
static bool kept; /* initialized here and stopped, with nobody using it */
static bool started;
static esp_netif_t *station_netif;
static esp_netif_t *point_netif;

static void log_cleanup(esp_err_t err)
{
    if (err != ESP_OK) ESP_LOGE("tcl_wifi", "cleanup: %s", esp_err_to_name(err));
}

/* WIFI_MODE_STA and WIFI_MODE_AP are bits, and WIFI_MODE_APSTA is both. */
static wifi_mode_t mode_of(unsigned who)
{
    return (who & (EXTRA_WIFI_STATION | EXTRA_WIFI_RADIO) ? WIFI_MODE_STA : 0) | (who & EXTRA_WIFI_POINT ? WIFI_MODE_AP : 0);
}

static void interface_started(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_STA_START) xEventGroupSetBits(arg, WIFI_MODE_STA);
    if (id == WIFI_EVENT_AP_START) xEventGroupSetBits(arg, WIFI_MODE_AP);
}

static void passed(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    xEventGroupSetBits(arg, PASSED);
}

/* Returns when the default loop has delivered every event that is in its queue: the default handlers of ESP-IDF use the
 * interfaces, which are not to be destroyed under them. */
static void drain_events(void)
{
    EventGroupHandle_t seen = xEventGroupCreate();
    esp_event_handler_instance_t handler;
    if (!seen) return;
    if (esp_event_handler_instance_register(EXTRA_WIFI_EVENT, 0, passed, seen, &handler) == ESP_OK) {
        if (esp_event_post(EXTRA_WIFI_EVENT, 0, NULL, 0, pdMS_TO_TICKS(EVENT_MS)) == ESP_OK)
            xEventGroupWaitBits(seen, PASSED, pdFALSE, pdTRUE, pdMS_TO_TICKS(EVENT_MS));
        log_cleanup(esp_event_handler_instance_unregister(EXTRA_WIFI_EVENT, 0, handler));
    }
    vEventGroupDelete(seen);
}

static esp_err_t start_driver(void)
{
    if (kept) {
        kept = false;
        owned = true;
        return ESP_OK;
    }
    wifi_mode_t mode;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (err == ESP_OK) return ESP_ERR_INVALID_STATE;
    if (err != ESP_ERR_WIFI_NOT_INIT) return err;
    err = nvs_flash_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&config);
    if (err != ESP_OK) return err;
    owned = true;
    return esp_wifi_set_storage(WIFI_STORAGE_RAM);
}

static void stop_driver(void)
{
    if (started) log_cleanup(esp_wifi_stop());
    started = false;
    if (KEPT) {
        kept = owned;
        owned = false;
        return;
    }
    if (owned) log_cleanup(esp_wifi_deinit());
    owned = false;
    if (station_netif || point_netif) drain_events();
    if (station_netif) esp_netif_destroy_default_wifi(station_netif);
    if (point_netif) esp_netif_destroy_default_wifi(point_netif);
    station_netif = point_netif = NULL;
}

/* The mode of these users, and the interfaces that come with it ready to use. */
static esp_err_t set_mode(unsigned who, wifi_config_t *point)
{
    const wifi_mode_t mode = mode_of(who);
    const wifi_mode_t added = mode & ~(started ? mode_of(users) : WIFI_MODE_NULL);
    if (started && mode == mode_of(users)) return ESP_OK;
    EventGroupHandle_t seen = NULL;
    esp_event_handler_instance_t handler = NULL;
    esp_err_t err = ESP_OK;
    if (added) {
        seen = xEventGroupCreate();
        if (!seen) return ESP_ERR_NO_MEM;
        err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, interface_started, seen, &handler);
    }
    if (err == ESP_OK) err = esp_wifi_set_mode(mode);
    if (err == ESP_OK && (added & WIFI_MODE_AP)) err = esp_wifi_set_config(WIFI_IF_AP, point);
    if (err == ESP_OK && !started) {
        err = esp_wifi_start();
        started = err == ESP_OK;
    }
    if (err == ESP_OK && added &&
        (xEventGroupWaitBits(seen, added, pdFALSE, pdTRUE, pdMS_TO_TICKS(EVENT_MS)) & added) != added) err = ESP_ERR_TIMEOUT;
    if (handler) log_cleanup(esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, handler));
    if (seen) vEventGroupDelete(seen);
    return err;
}

static esp_err_t add_netif(const esp_netif_config_t *config, esp_err_t (*attach)(esp_netif_t *), esp_err_t (*handlers)(void),
    esp_netif_t **netif)
{
    *netif = esp_netif_new(config);
    if (!*netif) return ESP_ERR_NO_MEM;
    esp_err_t err = attach(*netif);
    if (err != ESP_OK) {
        esp_netif_destroy(*netif);
        *netif = NULL;
        return err;
    }
    return handlers();
}

static esp_err_t open_station(void)
{
    if (station_netif) return ESP_OK;
    /* the interface starts at the event of a station started, which is over */
    if (users & EXTRA_WIFI_RADIO) return ESP_ERR_INVALID_STATE;
    const esp_netif_config_t config = ESP_NETIF_DEFAULT_WIFI_STA();
    return add_netif(&config, esp_netif_attach_wifi_station, esp_wifi_set_default_wifi_sta_handlers, &station_netif);
}

#if CONFIG_ESP_WIFI_SOFTAP_SUPPORT
static esp_err_t open_point(wifi_config_t *point, const esp_netif_ip_info_t *address)
{
    if (!point->ap.channel) {
        wifi_second_chan_t second;
        if (!started || esp_wifi_get_channel(&point->ap.channel, &second) != ESP_OK || !point->ap.channel) point->ap.channel = 1;
    }
    if (!point_netif) {
        const esp_netif_config_t config = ESP_NETIF_DEFAULT_WIFI_AP();
        esp_err_t err = add_netif(&config, esp_netif_attach_wifi_ap, esp_wifi_set_default_wifi_ap_handlers, &point_netif);
        if (err != ESP_OK) return err;
    } else {
        drain_events(); /* the end of the access point before this one */
    }
    /* the address is changed only with the DHCP server stopped; it starts with the interface */
    esp_netif_dhcps_stop(point_netif);
    esp_err_t err = esp_netif_set_ip_info(point_netif, address);
    dhcps_offer_t offer = OFFER_DNS;
    esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4 = address->ip};
    if (err == ESP_OK) err = esp_netif_dhcps_option(point_netif, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof offer);
    if (err == ESP_OK) err = esp_netif_set_dns_info(point_netif, ESP_NETIF_DNS_MAIN, &dns);
    if (err == ESP_OK) err = esp_netif_dhcps_start(point_netif);
    return err;
}
#endif

esp_err_t extra_wifi_open(extra_wifi_user_t user, wifi_config_t *point, const esp_netif_ip_info_t *address, esp_netif_t **netif)
{
    pthread_mutex_lock(&lock);
    esp_err_t err = owned ? ESP_OK : start_driver();
    if (err == ESP_OK && user != EXTRA_WIFI_RADIO) {
        err = esp_netif_init();
        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK; /* it is there already */
    }
    if (err == ESP_OK && user == EXTRA_WIFI_STATION) err = open_station();
#if CONFIG_ESP_WIFI_SOFTAP_SUPPORT
    if (err == ESP_OK && user == EXTRA_WIFI_POINT) err = open_point(point, address);
#endif
    if (err == ESP_OK) {
        err = set_mode(users | user, point);
        if (err != ESP_OK && users) log_cleanup(esp_wifi_set_mode(mode_of(users)));
    }
    if (err == ESP_OK) {
        users |= user;
        if (netif) *netif = user == EXTRA_WIFI_POINT ? point_netif : station_netif;
    } else if (!users) {
        stop_driver();
    }
    pthread_mutex_unlock(&lock);
    return err;
}

void extra_wifi_close(extra_wifi_user_t user)
{
    pthread_mutex_lock(&lock);
    const unsigned left = users & ~user;
    if (!left) {
        stop_driver();
    } else {
        if (user == EXTRA_WIFI_STATION) esp_wifi_disconnect();
        log_cleanup(set_mode(left, NULL));
    }
    users = left;
    pthread_mutex_unlock(&lock);
}

bool extra_wifi_owned(void)
{
    pthread_mutex_lock(&lock);
    const bool result = owned;
    pthread_mutex_unlock(&lock);
    return result;
}
