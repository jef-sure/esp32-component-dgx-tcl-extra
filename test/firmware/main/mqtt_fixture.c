#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mqtt_fixture_tcl.h"
#include "uninterrupted.h"

#define MQTT_TEST_PORT 18883
#define TEST_TOPIC "dgx/test"
#define TEST_PAYLOAD_SIZE 2048

static atomic_int state;
static int listener;
static int failure;

typedef struct {
    uint8_t header;
    size_t size;
    uint8_t data[4096];
} packet_t;

static bool transfer(int fd, uint8_t *data, size_t size, bool writing)
{
    while (size) {
        int n = UNINTERRUPTED(writing ? send(fd, data, size, 0) : recv(fd, data, size, 0));
        if (n <= 0) return false;
        data += n;
        size -= n;
    }
    return true;
}

static bool read_packet(int fd, packet_t *packet)
{
    if (!transfer(fd, &packet->header, 1, false)) return false;
    packet->size = 0;
    for (unsigned shift = 0; shift < 28; shift += 7) {
        uint8_t next;
        if (!transfer(fd, &next, 1, false)) return false;
        packet->size += (size_t)(next & 127) << shift;
        if (!(next & 128)) return packet->size <= sizeof packet->data && transfer(fd, packet->data, packet->size, false);
    }
    return false;
}

static bool send_packet(int fd, uint8_t header, uint8_t *body, size_t size)
{
    uint8_t bytes[5] = {header};
    size_t count = 1, remaining = size;
    do {
        bytes[count++] = (remaining & 127) | (remaining > 127 ? 128 : 0);
        remaining >>= 7;
    } while (remaining);
    return transfer(fd, bytes, count, true) && transfer(fd, body, size, true);
}

static bool read_connect(int fd, packet_t *packet, uint8_t reason)
{
    uint8_t ack[] = {0, reason};
    return read_packet(fd, packet) && packet->header == 0x10 && packet->size >= 10 &&
        !memcmp(packet->data, "\0\4MQTT\4", 7) && send_packet(fd, 0x20, ack, sizeof ack);
}

static bool topic_at(const uint8_t *data, size_t size)
{
    return size >= sizeof TEST_TOPIC + 1 && data[0] == 0 && data[1] == sizeof TEST_TOPIC - 1 &&
        !memcmp(data + 2, TEST_TOPIC, sizeof TEST_TOPIC - 1);
}

static int exchange(int fd, packet_t *packet)
{
    if (!read_connect(fd, packet, 0)) return 1;
    if (!read_packet(fd, packet) || packet->header != 0x82 || packet->size != sizeof TEST_TOPIC + 4 ||
        !topic_at(packet->data + 2, packet->size - 2) || packet->data[packet->size - 1] != 1) return 2;
    uint8_t ack[] = {packet->data[0], packet->data[1], 1};
    if (!send_packet(fd, 0x90, ack, sizeof ack)) return 3;
    /* A retained QoS 1 message exceeds the SDK's default input buffer. */
    uint8_t *body = packet->data;
    body[0] = 0;
    body[1] = sizeof TEST_TOPIC - 1;
    memcpy(body + 2, TEST_TOPIC, sizeof TEST_TOPIC - 1);
    size_t offset = sizeof TEST_TOPIC + 1;
    body[offset++] = 0x12;
    body[offset++] = 0x34;
    for (size_t i = 0; i < TEST_PAYLOAD_SIZE; ++i) body[offset + i] = (uint8_t)(i % 256);
    if (!send_packet(fd, 0x33, body, offset + TEST_PAYLOAD_SIZE)) return 4;
    if (!read_packet(fd, packet) || packet->header != 0x40 || packet->size != 2 || packet->data[0] != 0x12 || packet->data[1] != 0x34) return 5;
    /* A larger QoS 0 message must be dropped by the receive limit. */
    body[0] = 0;
    body[1] = sizeof TEST_TOPIC - 1;
    memcpy(body + 2, TEST_TOPIC, sizeof TEST_TOPIC - 1);
    memset(body + offset - 2, 0x55, TEST_PAYLOAD_SIZE + 128);
    if (!send_packet(fd, 0x30, body, offset - 2 + TEST_PAYLOAD_SIZE + 128)) return 13;
    /* Publication from Tcl uses binary bytes and QoS 1 with retain. */
    if (!read_packet(fd, packet) || packet->header != 0x33 || !topic_at(packet->data, packet->size) ||
        packet->size != offset + 4 || memcmp(packet->data + offset, "\0\xff\x80\x7f", 4)) return 6;
    if (!send_packet(fd, 0x40, packet->data + offset - 2, 2)) return 7;
    /* QoS 2 publication requires PUBREC, PUBREL and PUBCOMP. */
    if (!read_packet(fd, packet) || packet->header != 0x34 || !topic_at(packet->data, packet->size) ||
        packet->size != offset + 4 || memcmp(packet->data + offset, "\0\xff\x80\x7f", 4)) return 8;
    uint8_t id[] = {packet->data[offset - 2], packet->data[offset - 1]};
    if (!send_packet(fd, 0x50, id, 2) || !read_packet(fd, packet) || packet->header != 0x62 ||
        packet->size != 2 || memcmp(packet->data, id, 2) || !send_packet(fd, 0x70, id, 2)) return 9;
    if (!read_packet(fd, packet) || packet->header != 0x31 || !topic_at(packet->data, packet->size) || packet->size != offset - 2) return 10;
    if (!read_packet(fd, packet) || packet->header != 0xa2 || packet->size != offset ||
        !topic_at(packet->data + 2, packet->size - 2) || !send_packet(fd, 0xb0, packet->data, 2)) return 11;
    if (!read_packet(fd, packet) || packet->header != 0xe0 || packet->size) return 12;
    return 0;
}

static int accept_client(void)
{
    int fd = UNINTERRUPTED(accept(listener, NULL, NULL));
    if (fd >= 0) {
        struct timeval timeout = {.tv_sec = 10};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    }
    return fd;
}

static void broker_task(void *arg)
{
    packet_t *packet = malloc(sizeof *packet);
    int fd = packet ? accept_client() : -1;
    failure = fd < 0 ? 20 : exchange(fd, packet);
    if (fd >= 0) close(fd);
    if (!failure) {
        fd = accept_client();
        if (fd < 0 || !read_connect(fd, packet, 5)) failure = 21;
        if (fd >= 0) close(fd);
    }
    if (!failure) {
        fd = accept_client();
        if (fd < 0 || !read_connect(fd, packet, 0) || !read_packet(fd, packet) || packet->header != 0xe0) failure = 22;
        if (fd >= 0) close(fd);
    }
    free(packet);
    close(listener);
    atomic_store(&state, 2);
    vTaskDelete(NULL);
}

dgx_tcl_status_t dgx_tcl_test_mqtt_start(dgx_tcl_call_t *call)
{
    if (atomic_load(&state)) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT test broker already started"));
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return dgx_tcl_error(call, DGX_TCL_LIT("MQTT test netif failed"));
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(MQTT_TEST_PORT), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    struct timeval timeout = {.tv_sec = 10};
    const int reuse = 1;
    if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) ||
        setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse) ||
        bind(listener, (struct sockaddr *)&address, sizeof address) || listen(listener, 1)) {
        if (listener >= 0) close(listener);
        return dgx_tcl_error(call, DGX_TCL_LIT("MQTT test listen failed"));
    }
    atomic_store(&state, 1);
    if (xTaskCreate(broker_task, "test_mqtt", 4096, NULL, tskIDLE_PRIORITY + 1, NULL) != pdPASS) {
        close(listener);
        atomic_store(&state, 0);
        return dgx_tcl_error(call, DGX_TCL_LIT("MQTT test task failed"));
    }
    return DGX_TCL_OK;
}

dgx_tcl_status_t dgx_tcl_test_mqtt_result(dgx_tcl_call_t *call)
{
    if (atomic_load(&state) != 2) return DGX_TCL_OK;
    atomic_store(&state, 0);
    return dgx_tcl_return_int(call, failure);
}

dgx_tcl_status_t mqtt_fixture_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_test_mqtt_commands, NULL);
}
