#pragma once
/* The sockets of the computer in place of those of lwIP, which the linux target of ESP-IDF leaves out by default. */
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

#define LWIP_IPV6 1
