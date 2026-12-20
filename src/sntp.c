#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "extra_sntp_tcl.h"

struct dgx_tcl_sntp {
    char *server;
};

static pthread_mutex_t sntp_lock = PTHREAD_MUTEX_INITIALIZER;
static bool sntp_in_use;
static atomic_bool synced;

static void time_synced(struct timeval *time)
{
    atomic_store(&synced, true);
}

void dgx_tcl_sntp_free(dgx_tcl_sntp_t *client)
{
    pthread_mutex_lock(&sntp_lock);
    esp_netif_sntp_deinit();
    sntp_in_use = false;
    pthread_mutex_unlock(&sntp_lock);
    free(client->server);
    free(client);
}

dgx_tcl_status_t dgx_tcl_sntp_sntp_new(dgx_tcl_call_t *call, dgx_tcl_str_t server)
{
    if (!server.len || memchr(server.text, '\0', server.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&sntp_lock);
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        pthread_mutex_unlock(&sntp_lock);
        return extra_error(call, err);
    }
    if (sntp_in_use || esp_sntp_enabled()) {
        pthread_mutex_unlock(&sntp_lock);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    dgx_tcl_sntp_t *client = calloc(1, sizeof *client);
    if (client) client->server = strndup(server.text, server.len);
    if (!client || !client->server) {
        free(client);
        pthread_mutex_unlock(&sntp_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(client->server);
    config.wait_for_sync = false;
    config.sync_cb = time_synced;
    atomic_store(&synced, false);
    err = esp_netif_sntp_init(&config);
    if (err == ESP_OK) sntp_in_use = true;
    else {
        free(client->server);
        free(client);
    }
    pthread_mutex_unlock(&sntp_lock);
    return err == ESP_OK ? dgx_tcl_return_instance(call, client) : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_sntp_sntp_synced(dgx_tcl_call_t *call, dgx_tcl_sntp_t *self)
{
    return dgx_tcl_return_bool(call, atomic_load(&synced));
}

dgx_tcl_status_t dgx_tcl_sntp_sntp_wait(dgx_tcl_call_t *call, dgx_tcl_sntp_t *self, int32_t timeout)
{
    int64_t *deadline = (int64_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL || !self) {
        free(deadline);
        call->state = 0;
        return call->entry == DGX_TCL_ENTRY_CANCEL ? DGX_TCL_OK : extra_error(call, ESP_ERR_INVALID_STATE);
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (atomic_load(&synced)) return DGX_TCL_OK;
        if (!timeout) return extra_error(call, ESP_ERR_TIMEOUT);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("SNTP wait requires a script that can wait"));
        deadline = malloc(sizeof *deadline);
        if (!deadline) return extra_error(call, ESP_ERR_NO_MEM);
        *deadline = timeout < 0 ? INT64_MAX : esp_timer_get_time() + (int64_t)timeout * 1000;
        call->state = (uintptr_t)deadline;
    }
    bool ready = atomic_load(&synced);
    if (!ready && esp_timer_get_time() < *deadline) return dgx_tcl_wait_ms(call, 50);
    free(deadline);
    call->state = 0;
    return ready ? DGX_TCL_OK : extra_error(call, ESP_ERR_TIMEOUT);
}

dgx_tcl_status_t dgx_tcl_extra_sntp_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_sntp_commands, NULL);
}
