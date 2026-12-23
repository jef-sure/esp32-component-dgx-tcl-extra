#pragma once
#include "esp_http_server.h"

/* open_fn of the server: the connection waits for its peer as long as the server is set to. */
esp_err_t host_http_session(httpd_handle_t server, int fd);
