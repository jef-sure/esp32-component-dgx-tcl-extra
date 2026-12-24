#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "ble_host.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "host/ble_hs.h"
#include "nvs_flash.h"
#include "pause.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "unconnected.h"

/* The host, in place of src/ble_host.c: there is no controller to sync with. */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const ble_host_owner_t *owner;
static bool initialized;
static atomic_bool started;

esp_err_t ble_host_claim(const ble_host_owner_t *claimant)
{
    pthread_mutex_lock(&lock);
    const bool taken = owner;
    if (!taken) owner = claimant;
    pthread_mutex_unlock(&lock);
    if (taken) return ESP_ERR_INVALID_STATE;
    UNCONNECTED("there is no BLE radio: nobody is found, and nobody connects");
    return ESP_OK;
}

void ble_host_unclaim(const ble_host_owner_t *claimant)
{
    pthread_mutex_lock(&lock);
    if (owner == claimant) owner = NULL;
    pthread_mutex_unlock(&lock);
}

esp_err_t ble_host_init(void)
{
    if (initialized) return ESP_ERR_INVALID_STATE;
    const esp_err_t err = nvs_flash_init();
    initialized = err == ESP_OK;
    return err;
}

esp_err_t ble_host_start(void)
{
    if (!initialized || atomic_load(&started)) return ESP_ERR_INVALID_STATE;
    /* A chip needs some time for it too: a script has the same chance to change its mind. */
    pause_us(30000);
    owner->sync(owner->context);
    atomic_store(&started, true);
    return ESP_OK;
}

esp_err_t ble_host_stop(void)
{
    ble_gap_disc_cancel();
    atomic_store(&started, false);
    initialized = false;
    return ESP_OK;
}

bool ble_host_initialized(void) { return initialized; }
bool ble_host_started(void) { return atomic_load(&started); }
bool ble_host_synced(void) { return atomic_load(&started); }
bool ble_host_broken(void) { return false; }

/* UUIDs, read and written as NimBLE does. */

static int digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* The bytes of the text from its end, count of them, with a dash allowed between two of them. Returns where the first
 * one begins, or -1. */
static int bytes_from_end(const char *text, int length, uint8_t *bytes, int count, bool dashes)
{
    int at = length;
    for (int i = 0; i < count; ++i) {
        if (dashes && i && at > 0 && text[at - 1] == '-') --at;
        if (at < 2) return -1;
        const int high = digit(text[at - 2]), low = digit(text[at - 1]);
        if (high < 0 || low < 0) return -1;
        bytes[i] = high << 4 | low;
        at -= 2;
    }
    return at;
}

int ble_uuid_from_str(ble_uuid_any_t *uuid, const char *text)
{
    /* 0000xxxx-0000-1000-8000-00805f9b34fb: a short UUID in its long form */
    static const uint8_t base[12] = {0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80, 0x00, 0x10, 0x00, 0x00};
    const size_t length = strlen(text);
    if (length < 4 || length > 36 || length % 2) return BLE_HS_EINVAL;
    uint8_t bytes[16] = {0};
    if (length <= 6) {
        if (bytes_from_end(text, length, bytes, 2, false) < 0) return BLE_HS_EINVAL;
        uuid->u16 = (ble_uuid16_t){.u = {BLE_UUID_TYPE_16}, .value = bytes[0] | bytes[1] << 8};
        return 0;
    }
    const bool is_long = length > 10;
    const int first = bytes_from_end(text, length, bytes, is_long ? 16 : 4, is_long);
    if (first < 0 || (is_long && first)) return BLE_HS_EINVAL;
    const uint8_t *tail = is_long ? bytes + 12 : bytes;
    const uint32_t value = tail[0] | tail[1] << 8 | tail[2] << 16 | (uint32_t)tail[3] << 24;
    if (is_long && memcmp(bytes, base, sizeof base)) {
        uuid->u128.u.type = BLE_UUID_TYPE_128;
        memcpy(uuid->u128.value, bytes, sizeof bytes);
    } else if (is_long && value <= UINT16_MAX) uuid->u16 = (ble_uuid16_t){.u = {BLE_UUID_TYPE_16}, .value = value};
    else uuid->u32 = (ble_uuid32_t){.u = {BLE_UUID_TYPE_32}, .value = value};
    return 0;
}

char *ble_uuid_to_str(const ble_uuid_t *uuid, char *text)
{
    const ble_uuid_any_t *any = (const ble_uuid_any_t *)uuid;
    if (uuid->type == BLE_UUID_TYPE_16) snprintf(text, BLE_UUID_STR_LEN, "0x%04x", (unsigned)any->u16.value);
    else if (uuid->type == BLE_UUID_TYPE_32) snprintf(text, BLE_UUID_STR_LEN, "0x%08" PRIx32, any->u32.value);
    else {
        char *to = text;
        for (int i = 15; i >= 0; --i) {
            to += sprintf(to, "%02x", any->u128.value[i]);
            if (i == 12 || i == 10 || i == 8 || i == 6) *to++ = '-';
        }
        *to = '\0';
    }
    return text;
}

int ble_uuid_cmp(const ble_uuid_t *a, const ble_uuid_t *b)
{
    if (a->type != b->type) return a->type - b->type;
    if (a->type == BLE_UUID_TYPE_128)
        return memcmp(((const ble_uuid128_t *)a)->value, ((const ble_uuid128_t *)b)->value, 16);
    const uint32_t x = a->type == BLE_UUID_TYPE_16 ? ((const ble_uuid16_t *)a)->value : ((const ble_uuid32_t *)a)->value;
    const uint32_t y = b->type == BLE_UUID_TYPE_16 ? ((const ble_uuid16_t *)b)->value : ((const ble_uuid32_t *)b)->value;
    return (x > y) - (x < y);
}

void ble_uuid_copy(ble_uuid_any_t *to, const ble_uuid_t *from)
{
    if (from->type == BLE_UUID_TYPE_16) to->u16 = *(const ble_uuid16_t *)from;
    else if (from->type == BLE_UUID_TYPE_32) to->u32 = *(const ble_uuid32_t *)from;
    else to->u128 = *(const ble_uuid128_t *)from;
}

int ble_addr_cmp(const ble_addr_t *a, const ble_addr_t *b)
{
    return a->type != b->type ? a->type - b->type : memcmp(a->val, b->val, sizeof a->val);
}

int ble_hs_id_infer_auto(int privacy, uint8_t *type)
{
    *type = BLE_ADDR_PUBLIC;
    return 0;
}

/* The scan. */

static struct {
    pthread_mutex_t lock;
    TimerHandle_t timer;
    int64_t end;
    bool active;
    ble_gap_event_fn *callback;
    void *arg;
} scan = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void scan_ended(TimerHandle_t timer)
{
    pthread_mutex_lock(&scan.lock);
    /* Not when it was cancelled, or another scan has begun since the timer fired. */
    const bool ended = scan.active && esp_timer_get_time() >= scan.end;
    if (ended) scan.active = false;
    ble_gap_event_fn *callback = scan.callback;
    void *arg = scan.arg;
    pthread_mutex_unlock(&scan.lock);
    struct ble_gap_event event = {.type = BLE_GAP_EVENT_DISC_COMPLETE};
    if (ended) callback(&event, arg);
}

int ble_gap_disc(uint8_t own_type, int32_t duration, const struct ble_gap_disc_params *params, ble_gap_event_fn *callback,
    void *arg)
{
    int rc = 0;
    pthread_mutex_lock(&scan.lock);
    if (!scan.timer) scan.timer = xTimerCreate("ble_scan", 1, pdFALSE, NULL, scan_ended);
    if (scan.active) rc = BLE_HS_EALREADY;
    /* two ticks more, so that it never fires before the end */
    else if (!scan.timer || xTimerChangePeriod(scan.timer, pdMS_TO_TICKS(duration) + 2, 0) != pdPASS) rc = BLE_HS_ENOMEM;
    else {
        scan.callback = callback;
        scan.arg = arg;
        scan.end = esp_timer_get_time() + (int64_t)duration * 1000;
        scan.active = true;
    }
    pthread_mutex_unlock(&scan.lock);
    return rc;
}

int ble_gap_disc_cancel(void)
{
    pthread_mutex_lock(&scan.lock);
    const bool was = scan.active;
    scan.active = false;
    pthread_mutex_unlock(&scan.lock);
    return was ? 0 : BLE_HS_EALREADY;
}

int ble_gap_disc_active(void)
{
    pthread_mutex_lock(&scan.lock);
    const bool active = scan.active;
    pthread_mutex_unlock(&scan.lock);
    return active;
}

/* The rest of GAP and GATT: accepted, and nothing comes of it. */

int ble_gap_connect(uint8_t own_type, const ble_addr_t *peer, int32_t duration, const struct ble_gap_conn_params *params,
    ble_gap_event_fn *callback, void *arg)
{
    return 0;
}

int ble_gap_conn_cancel(void) { return 0; }
int ble_gap_terminate(uint16_t conn, uint8_t reason) { return BLE_HS_ENOTCONN; }
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields) { return 0; }

int ble_gap_adv_start(uint8_t own_type, const ble_addr_t *peer, int32_t duration, const struct ble_gap_adv_params *params,
    ble_gap_event_fn *callback, void *arg)
{
    return 0;
}

void ble_svc_gap_init(void) {}
int ble_svc_gap_device_name_set(const char *name) { return 0; }
void ble_svc_gatt_init(void) {}
int ble_gatts_count_cfg(const struct ble_gatt_svc_def *services) { return 0; }

int ble_gatts_add_svcs(const struct ble_gatt_svc_def *services)
{
    uint16_t handle = 0;
    for (const struct ble_gatt_svc_def *service = services; service->type; ++service) {
        ++handle;
        for (const struct ble_gatt_chr_def *chr = service->characteristics; chr && chr->uuid; ++chr) {
            handle += 2; /* its declaration, then its value */
            if (chr->val_handle) *chr->val_handle = handle;
            if (chr->flags & BLE_GATT_CHR_F_NOTIFY) ++handle;
        }
    }
    return 0;
}

void ble_gatts_chr_updated(uint16_t handle) {}

int ble_gattc_exchange_mtu(uint16_t conn, ble_gatt_mtu_fn *callback, void *arg) { return BLE_HS_ENOTCONN; }
int ble_gattc_disc_all_svcs(uint16_t conn, ble_gatt_disc_svc_fn *callback, void *arg) { return BLE_HS_ENOTCONN; }

int ble_gattc_disc_all_chrs(uint16_t conn, uint16_t start, uint16_t end, ble_gatt_chr_fn *callback, void *arg)
{
    return BLE_HS_ENOTCONN;
}

int ble_gattc_disc_all_dscs(uint16_t conn, uint16_t start, uint16_t end, ble_gatt_dsc_fn *callback, void *arg)
{
    return BLE_HS_ENOTCONN;
}

int ble_gattc_read_long(uint16_t conn, uint16_t handle, uint16_t offset, ble_gatt_attr_fn *callback, void *arg)
{
    return BLE_HS_ENOTCONN;
}

int ble_gattc_write_flat(uint16_t conn, uint16_t handle, const void *data, uint16_t size, ble_gatt_attr_fn *callback,
    void *arg)
{
    return BLE_HS_ENOTCONN;
}

int ble_gattc_write_no_rsp_flat(uint16_t conn, uint16_t handle, const void *data, uint16_t size)
{
    return BLE_HS_ENOTCONN;
}

int ble_gattc_write_long(uint16_t conn, uint16_t handle, uint16_t offset, struct os_mbuf *om, ble_gatt_attr_fn *callback,
    void *arg)
{
    return BLE_HS_ENOTCONN;
}

uint16_t ble_att_mtu(uint16_t conn) { return 0; }
int ble_att_set_preferred_mtu(uint16_t mtu) { return 0; }

/* No packet comes, so none of these is ever called. */

int ble_hs_adv_parse_fields(struct ble_hs_adv_fields *fields, const uint8_t *data, uint8_t size) { return BLE_HS_EINVAL; }
int os_mbuf_append(struct os_mbuf *om, const void *data, uint16_t size) { return BLE_HS_ENOMEM; }
int os_mbuf_copydata(const struct os_mbuf *om, int offset, int size, void *to) { return -1; }
struct os_mbuf *ble_hs_mbuf_from_flat(const void *data, uint16_t size) { return NULL; }

int ble_hs_mbuf_to_flat(const struct os_mbuf *om, void *to, uint16_t room, uint16_t *copied)
{
    return BLE_HS_EINVAL;
}
