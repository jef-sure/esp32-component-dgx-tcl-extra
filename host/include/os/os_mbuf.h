#pragma once
/* The buffers of NimBLE for ESP-IDF's linux target. No packet ever comes there, so nobody makes one. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct os_mbuf {
    uint16_t size;
    uint8_t *data;
};

#define OS_MBUF_PKTLEN(om) ((om)->size)

int os_mbuf_append(struct os_mbuf *om, const void *data, uint16_t size);
int os_mbuf_copydata(const struct os_mbuf *om, int offset, int size, void *to);
struct os_mbuf *ble_hs_mbuf_from_flat(const void *data, uint16_t size);
int ble_hs_mbuf_to_flat(const struct os_mbuf *om, void *to, uint16_t room, uint16_t *copied);

#ifdef __cplusplus
}
#endif
