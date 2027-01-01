#pragma once
#include <netinet/in.h>

#include "esp_err.h"

/* Every network class calls this first, from the task of the interpreter. */
esp_err_t host_network_init(void);

/* The address the computer reaches other networks from; its loopback one when it reaches none. */
struct in_addr host_own_address(void);
