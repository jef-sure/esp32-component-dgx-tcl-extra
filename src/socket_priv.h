#pragma once

#include <errno.h>
#include <string.h>
#include "esp_netif.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "extra_priv.h"

static inline dgx_tcl_status_t extra_socket_error(dgx_tcl_call_t *call, int error)
{
    return dgx_tcl_error_code(call, NULL, "POSIX", strerror(error), error);
}

static inline bool extra_socket_would_block(int error)
{
    return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
}

static inline int64_t extra_socket_deadline(int32_t timeout)
{
    return timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
}

static inline bool extra_socket_address(int family, dgx_tcl_str_t text, uint16_t port,
    struct sockaddr_storage *storage, socklen_t *length)
{
    memset(storage, 0, sizeof *storage);
    if (text.len && memchr(text.text, '\0', text.len)) return false;
    if (family == AF_INET) {
        struct sockaddr_in *address = (struct sockaddr_in *)storage;
        address->sin_family = AF_INET;
        address->sin_port = htons(port);
        *length = sizeof *address;
        return !text.len || inet_pton(AF_INET, text.text, &address->sin_addr) == 1;
    }
#if LWIP_IPV6
    struct sockaddr_in6 *address = (struct sockaddr_in6 *)storage;
    address->sin6_family = AF_INET6;
    address->sin6_port = htons(port);
    *length = sizeof *address;
    return !text.len || inet_pton(AF_INET6, text.text, &address->sin6_addr) == 1;
#else
    return false;
#endif
}

static inline dgx_tcl_status_t extra_socket_endpoint(dgx_tcl_call_t *call, const struct sockaddr_storage *storage)
{
    char text[INET6_ADDRSTRLEN];
    const void *address;
    uint16_t port;
    int family = storage->ss_family;
    if (family == AF_INET) {
        const struct sockaddr_in *ipv4 = (const struct sockaddr_in *)storage;
        address = &ipv4->sin_addr;
        port = ntohs(ipv4->sin_port);
    } else {
#if LWIP_IPV6
        const struct sockaddr_in6 *ipv6 = (const struct sockaddr_in6 *)storage;
        address = &ipv6->sin6_addr;
        port = ntohs(ipv6->sin6_port);
#else
        return extra_error(call, ESP_ERR_NOT_SUPPORTED);
#endif
    }
    if (!inet_ntop(family, address, text, sizeof text)) return extra_socket_error(call, errno);
    if (dgx_tcl_append_str(call, DGX_TCL_LIT("address")) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, text, strlen(text)) != DGX_TCL_OK ||
        dgx_tcl_append_str(call, DGX_TCL_LIT("port")) != DGX_TCL_OK || dgx_tcl_append_int(call, port) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return DGX_TCL_OK;
}
