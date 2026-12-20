#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_netif.h"
#include "mdns.h"
#include "extra_mdns_tcl.h"

struct dgx_tcl_mdns {
    bool started;
};

static pthread_mutex_t mdns_lock = PTHREAD_MUTEX_INITIALIZER;
static bool mdns_in_use;

static bool alnum_ascii(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
}

static bool valid_label(dgx_tcl_str_t name)
{
    if (!name.len || name.len > 63 || !alnum_ascii(name.text[0]) || !alnum_ascii(name.text[name.len - 1])) return false;
    for (size_t i = 1; i + 1 < name.len; ++i)
        if (!alnum_ascii(name.text[i]) && name.text[i] != '-') return false;
    return true;
}

void dgx_tcl_mdns_free(dgx_tcl_mdns_t *responder)
{
    pthread_mutex_lock(&mdns_lock);
    if (responder->started) mdns_free();
    mdns_in_use = false;
    pthread_mutex_unlock(&mdns_lock);
    free(responder);
}

dgx_tcl_status_t dgx_tcl_mdns_mdns_new(dgx_tcl_call_t *call, dgx_tcl_str_t hostname)
{
    if (!valid_label(hostname)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&mdns_lock);
    char existing[64];
    if (mdns_in_use || mdns_hostname_get(existing) == ESP_OK) {
        pthread_mutex_unlock(&mdns_lock);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    dgx_tcl_mdns_t *responder = calloc(1, sizeof *responder);
    if (!responder) {
        pthread_mutex_unlock(&mdns_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = esp_event_loop_create_default();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = mdns_init();
    if (err == ESP_OK) {
        responder->started = true;
        err = mdns_hostname_set(hostname.text);
    }
    if (err == ESP_OK) mdns_in_use = true;
    else {
        if (responder->started) mdns_free();
        free(responder);
    }
    pthread_mutex_unlock(&mdns_lock);
    return err == ESP_OK ? dgx_tcl_return_instance(call, responder) : extra_error(call, err);
}

static bool valid_service(dgx_tcl_str_t service)
{
    if (service.len < 2 || service.len > 63 || service.text[0] != '_') return false;
    dgx_tcl_str_t label = {.text = service.text + 1, .len = service.len - 1};
    return valid_label(label);
}

static const char *protocol_name(dgx_tcl_mdns_protocol_t protocol)
{
    return protocol == DGX_TCL_MDNS_PROTOCOL_UDP ? "_udp" : "_tcp";
}

dgx_tcl_status_t dgx_tcl_mdns_mdns_add_service(dgx_tcl_call_t *call, dgx_tcl_mdns_t *self,
    dgx_tcl_str_t service, int32_t port, dgx_tcl_mdns_protocol_t protocol)
{
    if (!valid_service(service) || port <= 0 || port > UINT16_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = mdns_service_add(NULL, service.text, protocol_name(protocol), port, NULL, 0);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_mdns_mdns_remove_service(dgx_tcl_call_t *call, dgx_tcl_mdns_t *self,
    dgx_tcl_str_t service, dgx_tcl_mdns_protocol_t protocol)
{
    if (!valid_service(service)) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = mdns_service_remove(service.text, protocol_name(protocol));
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_extra_mdns_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_mdns_commands, NULL);
}
