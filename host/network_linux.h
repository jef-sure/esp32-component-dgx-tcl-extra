#pragma once
#include "esp_err.h"

/* Every network class calls this first, from the task of the interpreter. */
esp_err_t host_network_init(void);
