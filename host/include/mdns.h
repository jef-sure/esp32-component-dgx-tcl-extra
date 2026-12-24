#pragma once
/*
 * mdns.h of the component espressif/mdns for the linux target of ESP-IDF, as far as this component uses it: the name
 * and the services are kept and not announced, the responder of the computer has its port.
 */
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *key;
    const char *value;
} mdns_txt_item_t;

esp_err_t mdns_init(void);
void mdns_free(void);
esp_err_t mdns_hostname_set(const char *hostname);
esp_err_t mdns_hostname_get(char *hostname);
esp_err_t mdns_service_add(const char *instance, const char *service, const char *protocol, uint16_t port,
    mdns_txt_item_t texts[], size_t count);
esp_err_t mdns_service_remove(const char *service, const char *protocol);

#ifdef __cplusplus
}
#endif
