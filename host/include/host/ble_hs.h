#pragma once
/*
 * The NimBLE API for ESP-IDF's linux target, as far as this component uses it, over a radio that hears nobody: a scan
 * finds nothing, a connection is never made, and a server advertises but nobody comes. The names and values are NimBLE's.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/os_mbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MYNEWT_VAL(name) MYNEWT_VAL_##name
#define MYNEWT_VAL_BLE_EXT_ADV 0

#define BLE_HS_FOREVER INT32_MAX
#define BLE_HS_CONN_HANDLE_NONE 0xffff

#define BLE_HS_EALREADY 2
#define BLE_HS_EINVAL 3
#define BLE_HS_ENOMEM 6
#define BLE_HS_ENOTCONN 7
#define BLE_HS_ETIMEOUT 13
#define BLE_HS_EDONE 14
#define BLE_HS_EBUSY 15
#define BLE_HS_ERR_ATT_BASE 0x100
#define BLE_HS_ATT_ERR(x) ((x) ? BLE_HS_ERR_ATT_BASE + (x) : 0)

#define BLE_ATT_ERR_ATTR_NOT_FOUND 0x0a
#define BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN 0x0d
#define BLE_ATT_ERR_UNLIKELY 0x0e
#define BLE_ATT_ERR_INSUFFICIENT_RES 0x11
#define BLE_ERR_REM_USER_CONN_TERM 0x13

/* UUIDs */

enum { BLE_UUID_TYPE_16 = 16, BLE_UUID_TYPE_32 = 32, BLE_UUID_TYPE_128 = 128 };

typedef struct {
    uint8_t type;
} ble_uuid_t;

typedef struct {
    ble_uuid_t u;
    uint16_t value;
} ble_uuid16_t;

typedef struct {
    ble_uuid_t u;
    uint32_t value;
} ble_uuid32_t;

typedef struct {
    ble_uuid_t u;
    uint8_t value[16]; /* the last byte of the text first */
} ble_uuid128_t;

typedef union {
    ble_uuid_t u;
    ble_uuid16_t u16;
    ble_uuid32_t u32;
    ble_uuid128_t u128;
} ble_uuid_any_t;

#define BLE_UUID_STR_LEN 37
#define BLE_UUID16_DECLARE(v) ((ble_uuid_t *)&(ble_uuid16_t){.u = {.type = BLE_UUID_TYPE_16}, .value = (v)})

int ble_uuid_from_str(ble_uuid_any_t *uuid, const char *text);
char *ble_uuid_to_str(const ble_uuid_t *uuid, char *text);
int ble_uuid_cmp(const ble_uuid_t *a, const ble_uuid_t *b);
void ble_uuid_copy(ble_uuid_any_t *to, const ble_uuid_t *from);

/* Addresses and advertisements */

#define BLE_ADDR_PUBLIC 0
#define BLE_ADDR_RANDOM 1

typedef struct {
    uint8_t type;
    uint8_t val[6];
} ble_addr_t;

int ble_addr_cmp(const ble_addr_t *a, const ble_addr_t *b);
int ble_hs_id_infer_auto(int privacy, uint8_t *type);

#define BLE_HS_ADV_F_DISC_GEN 0x02
#define BLE_HS_ADV_F_BREDR_UNSUP 0x04

struct ble_hs_adv_fields {
    uint8_t flags;
    const ble_uuid16_t *uuids16;
    uint8_t num_uuids16;
    const ble_uuid32_t *uuids32;
    uint8_t num_uuids32;
    const ble_uuid128_t *uuids128;
    uint8_t num_uuids128;
    const uint8_t *name;
    uint8_t name_len;
    unsigned name_is_complete : 1;
};

int ble_hs_adv_parse_fields(struct ble_hs_adv_fields *fields, const uint8_t *data, uint8_t size);

/* GAP */

#define BLE_GAP_EVENT_CONNECT 0
#define BLE_GAP_EVENT_DISCONNECT 1
#define BLE_GAP_EVENT_DISC 7
#define BLE_GAP_EVENT_DISC_COMPLETE 8
#define BLE_GAP_EVENT_ADV_COMPLETE 9
#define BLE_GAP_EVENT_NOTIFY_RX 12

#define BLE_GAP_CONN_MODE_UND 2
#define BLE_GAP_DISC_MODE_GEN 2

struct ble_gap_event {
    uint8_t type;
    union {
        struct {
            int status;
            uint16_t conn_handle;
        } connect;
        struct {
            int reason;
            struct {
                uint16_t conn_handle;
            } conn;
        } disconnect;
        struct {
            ble_addr_t addr;
            int8_t rssi;
            uint8_t length_data;
            const uint8_t *data;
        } disc;
        struct {
            int reason;
        } disc_complete;
        struct {
            struct os_mbuf *om;
            uint16_t attr_handle;
            uint16_t conn_handle;
            uint8_t indication;
        } notify_rx;
    };
};

typedef int ble_gap_event_fn(struct ble_gap_event *event, void *arg);

struct ble_gap_adv_params {
    uint8_t conn_mode;
    uint8_t disc_mode;
};

struct ble_gap_disc_params {
    uint8_t passive;
    uint8_t filter_duplicates;
};

struct ble_gap_conn_params;

int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *fields);
int ble_gap_adv_start(uint8_t own_type, const ble_addr_t *peer, int32_t duration, const struct ble_gap_adv_params *params,
    ble_gap_event_fn *callback, void *arg);
/* BLE_GAP_EVENT_DISC_COMPLETE comes at the end of the duration, in ms. */
int ble_gap_disc(uint8_t own_type, int32_t duration, const struct ble_gap_disc_params *params, ble_gap_event_fn *callback,
    void *arg);
int ble_gap_disc_cancel(void);
int ble_gap_disc_active(void);
/* Starts and never ends: whoever waits for the connection has a deadline and cancels it. */
int ble_gap_connect(uint8_t own_type, const ble_addr_t *peer, int32_t duration, const struct ble_gap_conn_params *params,
    ble_gap_event_fn *callback, void *arg);
int ble_gap_conn_cancel(void);
int ble_gap_terminate(uint16_t conn, uint8_t reason);

/* GATT, the server */

#define BLE_GATT_SVC_TYPE_PRIMARY 1
#define BLE_GATT_ACCESS_OP_READ_CHR 0
#define BLE_GATT_ACCESS_OP_WRITE_CHR 1
#define BLE_GATT_CHR_F_READ 0x02
#define BLE_GATT_CHR_F_WRITE_NO_RSP 0x04
#define BLE_GATT_CHR_F_WRITE 0x08
#define BLE_GATT_CHR_F_NOTIFY 0x10

struct ble_gatt_access_ctxt {
    uint8_t op;
    struct os_mbuf *om;
};

typedef int ble_gatt_access_fn(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *context, void *arg);

struct ble_gatt_chr_def {
    const ble_uuid_t *uuid;
    ble_gatt_access_fn *access_cb;
    void *arg;
    uint32_t flags;
    uint16_t *val_handle;
};

struct ble_gatt_svc_def {
    uint8_t type;
    const ble_uuid_t *uuid;
    const struct ble_gatt_chr_def *characteristics;
};

int ble_gatts_count_cfg(const struct ble_gatt_svc_def *services);
int ble_gatts_add_svcs(const struct ble_gatt_svc_def *services);
void ble_gatts_chr_updated(uint16_t handle);

/* GATT, the client: without a connection each call fails with BLE_HS_ENOTCONN. */

#define BLE_GATT_CHR_PROP_BROADCAST 0x01
#define BLE_GATT_CHR_PROP_READ 0x02
#define BLE_GATT_CHR_PROP_WRITE_NO_RSP 0x04
#define BLE_GATT_CHR_PROP_WRITE 0x08
#define BLE_GATT_CHR_PROP_NOTIFY 0x10
#define BLE_GATT_CHR_PROP_INDICATE 0x20
#define BLE_GATT_CHR_PROP_AUTH_SIGN_WRITE 0x40

struct ble_gatt_error {
    uint16_t status;
    uint16_t att_handle;
};

struct ble_gatt_svc {
    uint16_t start_handle;
    uint16_t end_handle;
    ble_uuid_any_t uuid;
};

struct ble_gatt_chr {
    uint16_t def_handle;
    uint16_t val_handle;
    uint8_t properties;
    ble_uuid_any_t uuid;
};

struct ble_gatt_dsc {
    uint16_t handle;
    ble_uuid_any_t uuid;
};

struct ble_gatt_attr {
    uint16_t handle;
    uint16_t offset;
    struct os_mbuf *om;
};

typedef int ble_gatt_mtu_fn(uint16_t conn, const struct ble_gatt_error *error, uint16_t mtu, void *arg);
typedef int ble_gatt_disc_svc_fn(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *service,
    void *arg);
typedef int ble_gatt_chr_fn(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg);
typedef int ble_gatt_dsc_fn(uint16_t conn, const struct ble_gatt_error *error, uint16_t value,
    const struct ble_gatt_dsc *descriptor, void *arg);
typedef int ble_gatt_attr_fn(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg);

int ble_gattc_exchange_mtu(uint16_t conn, ble_gatt_mtu_fn *callback, void *arg);
int ble_gattc_disc_all_svcs(uint16_t conn, ble_gatt_disc_svc_fn *callback, void *arg);
int ble_gattc_disc_all_chrs(uint16_t conn, uint16_t start, uint16_t end, ble_gatt_chr_fn *callback, void *arg);
int ble_gattc_disc_all_dscs(uint16_t conn, uint16_t start, uint16_t end, ble_gatt_dsc_fn *callback, void *arg);
int ble_gattc_read_long(uint16_t conn, uint16_t handle, uint16_t offset, ble_gatt_attr_fn *callback, void *arg);
int ble_gattc_write_flat(uint16_t conn, uint16_t handle, const void *data, uint16_t size, ble_gatt_attr_fn *callback,
    void *arg);
int ble_gattc_write_no_rsp_flat(uint16_t conn, uint16_t handle, const void *data, uint16_t size);
int ble_gattc_write_long(uint16_t conn, uint16_t handle, uint16_t offset, struct os_mbuf *om, ble_gatt_attr_fn *callback,
    void *arg);

uint16_t ble_att_mtu(uint16_t conn);
int ble_att_set_preferred_mtu(uint16_t mtu);

#ifdef __cplusplus
}
#endif
