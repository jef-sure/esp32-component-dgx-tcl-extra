#include <stdio.h>
#include "socket_priv.h"
#include "tcp_connect.h"

static int connect_one(const struct addrinfo *address, int64_t deadline, bool (*cancelled)(void *arg), void *arg)
{
    int fd = socket(address->ai_family, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {close(fd); return -1;}
    if (connect(fd, address->ai_addr, address->ai_addrlen) == 0) return fd;
    if (errno == EINPROGRESS || extra_socket_would_block(errno)) {
        while (!cancelled(arg) && esp_timer_get_time() < deadline) {
            fd_set writable, errors;
            FD_ZERO(&writable); FD_SET(fd, &writable);
            FD_ZERO(&errors); FD_SET(fd, &errors);
            struct timeval delay = {.tv_usec = 20000};
            int n = select(fd + 1, NULL, &writable, &errors, &delay);
            if (n < 0 && !extra_socket_would_block(errno)) break;
            if (n > 0) {
                int problem;
                socklen_t size = sizeof problem;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &problem, &size) == 0 && !problem) return fd;
                break;
            }
        }
    }
    close(fd);
    return -1;
}

int extra_tcp_connect(int family, const char *host, uint16_t port, int64_t deadline,
    bool (*cancelled)(void *arg), void *arg, esp_err_t *err)
{
    char service[8];
    snprintf(service, sizeof service, "%u", (unsigned)port);
    struct addrinfo hints = {.ai_family = family, .ai_socktype = SOCK_STREAM};
    struct addrinfo *addresses;
    if (getaddrinfo(host, service, &hints, &addresses)) {
        *err = ESP_ERR_NOT_FOUND;
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *address = addresses; address && !cancelled(arg) && esp_timer_get_time() < deadline; address = address->ai_next) {
        fd = connect_one(address, deadline, cancelled, arg);
        if (fd >= 0) break;
    }
    freeaddrinfo(addresses);
    *err = fd >= 0 ? ESP_OK : cancelled(arg) ? ESP_ERR_INVALID_STATE : esp_timer_get_time() >= deadline ? ESP_ERR_TIMEOUT : ESP_FAIL;
    return fd;
}
