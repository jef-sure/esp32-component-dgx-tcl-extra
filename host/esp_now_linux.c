/*
 * ESP-NOW on the linux target. The air is a multicast group of UDP on the loopback interface, at the port the
 * environment variable DGX_ESP_NOW gives; without it nobody hears. A packet to one receiver is answered, as the radio
 * does it, and no answer in time means it is not delivered.
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "esp_now.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "io.h"
#include "unconnected.h"

#define GROUP 0xefff4e4f /* 239.255.78.79 */
#define ANSWER_US 50000

enum { DATA, ANSWER };

typedef struct {
    uint8_t kind;
    uint8_t number;
    uint8_t to[ESP_NOW_ETH_ALEN];
    uint8_t from[ESP_NOW_ETH_ALEN];
    uint8_t encrypted;
    uint8_t key[ESP_NOW_KEY_LEN];
    uint8_t data[ESP_NOW_MAX_DATA_LEN];
} frame_t;
#define HEADER offsetof(frame_t, data)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static esp_now_peer_info_t peers[ESP_NOW_MAX_TOTAL_PEER_NUM];
static unsigned peer_count;
static uint8_t own[ESP_NOW_ETH_ALEN];
static int fd = -1;
static struct sockaddr_in group;
static _Atomic(esp_now_recv_cb_t) on_receive;
static _Atomic(esp_now_send_cb_t) on_sent;
static atomic_bool stopping;
static SemaphoreHandle_t stopped;
/* the packet that waits for its answer; the number is 0 when there is none */
static uint8_t waiting, last_number;
static uint8_t waiting_for[ESP_NOW_ETH_ALEN];
static int64_t answer_until;

static bool is_everyone(const uint8_t *mac)
{
    return !memcmp(mac, "\xff\xff\xff\xff\xff\xff", ESP_NOW_ETH_ALEN);
}

static esp_now_peer_info_t *find(const uint8_t *mac)
{
    for (unsigned i = 0; i < peer_count; ++i) {
        if (!memcmp(peers[i].peer_addr, mac, ESP_NOW_ETH_ALEN)) return &peers[i];
    }
    return NULL;
}

static void transmit(const frame_t *frame, size_t size)
{
    if (fd >= 0) sendto(fd, frame, HEADER + size, 0, (const struct sockaddr *)&group, sizeof group);
}

/* Ends the wait for an answer; the callback is called without the lock, as it may take one of its own. */
static void finish(bool good)
{
    uint8_t mac[ESP_NOW_ETH_ALEN];
    pthread_mutex_lock(&lock);
    const bool was = waiting;
    waiting = 0;
    memcpy(mac, waiting_for, sizeof mac);
    pthread_mutex_unlock(&lock);
    esp_now_send_cb_t callback = atomic_load(&on_sent);
    if (!was || !callback) return;
    const esp_now_send_status_t status = good ? ESP_NOW_SEND_SUCCESS : ESP_NOW_SEND_FAIL;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
    callback(&(esp_now_send_info_t){.des_addr = mac}, status);
#else
    callback(mac, status);
#endif
}

static void hear(frame_t *frame, size_t size)
{
    const bool mine = !memcmp(frame->to, own, sizeof own);
    if (!memcmp(frame->from, own, sizeof own) || (!mine && !is_everyone(frame->to))) return;
    pthread_mutex_lock(&lock);
    const bool answered = frame->kind == ANSWER && frame->number == waiting && !memcmp(frame->from, waiting_for, sizeof own);
    const esp_now_peer_info_t *peer = find(frame->from);
    const bool readable = !frame->encrypted || (peer && peer->encrypt && !memcmp(peer->lmk, frame->key, sizeof frame->key));
    pthread_mutex_unlock(&lock);
    if (answered) finish(true);
    if (frame->kind != DATA) return;
    if (mine) {
        frame_t answer = {.kind = ANSWER, .number = frame->number};
        memcpy(answer.to, frame->from, sizeof own);
        memcpy(answer.from, own, sizeof own);
        transmit(&answer, 0);
    }
    wifi_pkt_rx_ctrl_t control = {.rssi = -40};
    const esp_now_recv_info_t info = {.src_addr = frame->from, .des_addr = frame->to, .rx_ctrl = &control};
    esp_now_recv_cb_t callback = atomic_load(&on_receive);
    if (readable && callback) callback(&info, frame->data, (int)size);
}

/* The task of the Wi-Fi driver. */
static void air(void *arg)
{
    while (!atomic_load(&stopping)) {
        frame_t frame;
        ssize_t size;
        while (fd >= 0 && (size = recv(fd, &frame, sizeof frame, MSG_DONTWAIT)) >= (ssize_t)HEADER) hear(&frame, size - HEADER);
        pthread_mutex_lock(&lock);
        const bool over = waiting && (fd < 0 || is_everyone(waiting_for) || esp_timer_get_time() >= answer_until);
        const bool good = is_everyone(waiting_for);
        pthread_mutex_unlock(&lock);
        if (over) finish(good);
        vTaskDelay(1);
    }
    xSemaphoreGive(stopped);
    vTaskDelete(NULL);
}

static int open_air(int port)
{
    int made = socket(AF_INET, SOCK_DGRAM, 0);
    if (made < 0) return -1;
    group = (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(GROUP)};
    const struct in_addr loopback = {.s_addr = htonl(INADDR_LOOPBACK)};
    const struct ip_mreq member = {.imr_multiaddr = group.sin_addr, .imr_interface = loopback};
    const int on = 1;
    if (setsockopt(made, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) || bind(made, (struct sockaddr *)&group, sizeof group) ||
        setsockopt(made, IPPROTO_IP, IP_ADD_MEMBERSHIP, &member, sizeof member) ||
        setsockopt(made, IPPROTO_IP, IP_MULTICAST_IF, &loopback, sizeof loopback)) {
        close(made);
        return -1;
    }
    return made;
}

esp_err_t esp_now_init(void)
{
    const uint32_t id = (uint32_t)getpid();
    own[0] = 2; /* an address of the kind anybody may take */
    memcpy(own + 2, &id, sizeof id);
    peer_count = 0;
    waiting = 0;
    const char *port = getenv("DGX_ESP_NOW");
    if (port) {
        fd = open_air(atoi(port));
        if (fd < 0) return ESP_FAIL;
    } else UNCONNECTED("no chip hears ESP-NOW: DGX_ESP_NOW is not set");
    atomic_store(&stopping, false);
    stopped = xSemaphoreCreateBinary();
    if (stopped && xTaskCreate(air, "esp_now", 4096, NULL, EXTRA_LINUX_TASK_PRIORITY, NULL) == pdPASS) return ESP_OK;
    if (stopped) vSemaphoreDelete(stopped);
    if (fd >= 0) close(fd);
    fd = -1;
    return ESP_ERR_NO_MEM;
}

esp_err_t esp_now_deinit(void)
{
    atomic_store(&stopping, true);
    xSemaphoreTake(stopped, portMAX_DELAY);
    vSemaphoreDelete(stopped);
    if (fd >= 0) close(fd);
    fd = -1;
    return ESP_OK;
}

esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback)
{
    atomic_store(&on_receive, callback);
    return ESP_OK;
}

esp_err_t esp_now_unregister_recv_cb(void)
{
    return esp_now_register_recv_cb(NULL);
}

esp_err_t esp_now_register_send_cb(esp_now_send_cb_t callback)
{
    atomic_store(&on_sent, callback);
    return ESP_OK;
}

esp_err_t esp_now_unregister_send_cb(void)
{
    return esp_now_register_send_cb(NULL);
}

esp_err_t esp_now_add_peer(const esp_now_peer_info_t *peer)
{
    esp_err_t err = ESP_OK;
    pthread_mutex_lock(&lock);
    if (find(peer->peer_addr)) err = ESP_ERR_ESPNOW_EXIST;
    else if (peer_count == ESP_NOW_MAX_TOTAL_PEER_NUM) err = ESP_ERR_ESPNOW_FULL;
    else peers[peer_count++] = *peer;
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t esp_now_del_peer(const uint8_t *mac)
{
    pthread_mutex_lock(&lock);
    esp_now_peer_info_t *peer = find(mac);
    if (peer) *peer = peers[--peer_count];
    pthread_mutex_unlock(&lock);
    return peer ? ESP_OK : ESP_ERR_ESPNOW_NOT_FOUND;
}

esp_err_t esp_now_send(const uint8_t *mac, const uint8_t *data, size_t size)
{
    frame_t frame = {.kind = DATA};
    pthread_mutex_lock(&lock);
    const esp_now_peer_info_t *peer = find(mac);
    if (peer) {
        frame.encrypted = peer->encrypt;
        memcpy(frame.key, peer->lmk, sizeof frame.key);
        if (!++last_number) ++last_number;
        frame.number = waiting = last_number;
        memcpy(waiting_for, mac, sizeof waiting_for);
        answer_until = esp_timer_get_time() + ANSWER_US;
    }
    pthread_mutex_unlock(&lock);
    if (!peer) return ESP_ERR_ESPNOW_NOT_FOUND;
    memcpy(frame.to, mac, sizeof frame.to);
    memcpy(frame.from, own, sizeof own);
    memcpy(frame.data, data, size);
    transmit(&frame, size);
    return ESP_OK;
}

esp_err_t esp_wifi_get_mac(wifi_interface_t interface, uint8_t *mac)
{
    memcpy(mac, own, sizeof own);
    return ESP_OK;
}

esp_err_t esp_wifi_get_channel(uint8_t *primary, wifi_second_chan_t *second)
{
    *primary = 1;
    *second = WIFI_SECOND_CHAN_NONE;
    return ESP_OK;
}
