/* The HTTP server of ESP-IDF waits for a peer in recv() and send(), and takes a wait that a signal has interrupted for
 * one that has timed out. FreeRTOS of the linux target sends a signal every tick, so a peer slower than a tick would
 * lose its connection. Here the wait is in select(), which ESP-IDF makes one that lets the other tasks run. */
#include <errno.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>

#include "http_session_linux.h"

/* 0 the connection is ready, or an error of the server */
static int wait_for(int fd, bool to_write)
{
    struct timeval limit = {0};
    socklen_t size = sizeof limit;
    if (fd >= FD_SETSIZE || getsockopt(fd, SOL_SOCKET, to_write ? SO_SNDTIMEO : SO_RCVTIMEO, &limit, &size) != 0) {
        return HTTPD_SOCK_ERR_FAIL;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    int ready = select(fd + 1, to_write ? NULL : &set, to_write ? &set : NULL, NULL, &limit);
    return ready > 0 ? 0 : ready == 0 ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

static int failed(int fd, bool to_write)
{
    if (errno == EINTR) return 0;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return wait_for(fd, to_write);
    return HTTPD_SOCK_ERR_FAIL;
}

static int session_send(httpd_handle_t server, int fd, const char *data, size_t size, int flags)
{
    if (!data) return HTTPD_SOCK_ERR_INVALID;
    for (;;) {
        int n = send(fd, data, size, flags | MSG_DONTWAIT);
        if (n >= 0 || (n = failed(fd, true)) != 0) return n;
    }
}

static int session_recv(httpd_handle_t server, int fd, char *data, size_t size, int flags)
{
    if (!data) return HTTPD_SOCK_ERR_INVALID;
    for (;;) {
        int n = recv(fd, data, size, flags | MSG_DONTWAIT);
        if (n >= 0 || (n = failed(fd, false)) != 0) return n;
    }
}

esp_err_t host_http_session(httpd_handle_t server, int fd)
{
    /* The system would let this grow to megabytes and tell of room only when a third is free: a peer that reads slowly
     * would look like one that does not read at all. */
    const int buffer = 64 * 1024;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buffer, sizeof buffer) != 0) return ESP_FAIL;
    esp_err_t err = httpd_sess_set_send_override(server, fd, session_send);
    return err == ESP_OK ? httpd_sess_set_recv_override(server, fd, session_recv) : err;
}
