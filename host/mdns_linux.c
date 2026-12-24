#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "mdns.h"
#include "unconnected.h"

typedef struct service {
    struct service *next;
    char name[2 * 64 + 1]; /* _http._tcp */
} service_t;

enum { SERVICES = 10 }; /* the default of the component */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static bool started;
static char name[64];
static service_t *services;

static service_t **find(const char *service, const char *protocol)
{
    const size_t length = strlen(service);
    service_t **link = &services;
    while (*link && (strncmp((*link)->name, service, length) || strcmp((*link)->name + length, protocol))) link = &(*link)->next;
    return link;
}

esp_err_t mdns_init(void)
{
    pthread_mutex_lock(&lock);
    started = true;
    pthread_mutex_unlock(&lock);
    return ESP_OK;
}

void mdns_free(void)
{
    pthread_mutex_lock(&lock);
    while (services) {
        service_t *service = services;
        services = service->next;
        free(service);
    }
    name[0] = '\0';
    started = false;
    pthread_mutex_unlock(&lock);
}

esp_err_t mdns_hostname_set(const char *hostname)
{
    if (!started) return ESP_ERR_INVALID_STATE;
    if (!hostname || !*hostname || strlen(hostname) >= sizeof name) return ESP_ERR_INVALID_ARG;
    pthread_mutex_lock(&lock);
    strcpy(name, hostname);
    pthread_mutex_unlock(&lock);
    UNCONNECTED("mDNS does not announce the name %s.local, nor its services", hostname);
    return ESP_OK;
}

esp_err_t mdns_hostname_get(char *hostname)
{
    if (!name[0]) return ESP_ERR_INVALID_STATE;
    strcpy(hostname, name);
    return ESP_OK;
}

esp_err_t mdns_service_add(const char *instance, const char *service, const char *protocol, uint16_t port,
    mdns_txt_item_t texts[], size_t count)
{
    if (!started) return ESP_ERR_INVALID_STATE;
    if (strlen(service) + strlen(protocol) >= sizeof services->name) return ESP_ERR_INVALID_ARG;
    esp_err_t err = ESP_OK;
    pthread_mutex_lock(&lock);
    unsigned had = 0;
    for (service_t *other = services; other; other = other->next) ++had;
    service_t **link = find(service, protocol);
    if (*link) err = ESP_ERR_INVALID_ARG;
    else if (had == SERVICES || !(*link = calloc(1, sizeof **link))) err = ESP_ERR_NO_MEM;
    else {
        strcpy((*link)->name, service);
        strcat((*link)->name, protocol);
    }
    pthread_mutex_unlock(&lock);
    return err;
}

esp_err_t mdns_service_remove(const char *service, const char *protocol)
{
    if (!started) return ESP_ERR_INVALID_STATE;
    pthread_mutex_lock(&lock);
    service_t **link = find(service, protocol), *found = *link;
    if (found) *link = found->next;
    pthread_mutex_unlock(&lock);
    free(found);
    return found ? ESP_OK : ESP_ERR_NOT_FOUND;
}
