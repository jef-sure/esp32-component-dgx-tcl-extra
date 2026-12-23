#include <signal.h>

#include "esp_event.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "io.h"
#include "network_linux.h"

esp_err_t host_network_init(void)
{
    /* A peer that has closed its connection is an error of send() to a program for lwIP, and ESP-IDF calls send() so;
     * to a program of the computer it is a signal as well, which would end it. */
    signal(SIGPIPE, SIG_IGN);
    /* The HTTP server and client of ESP-IDF post events to the default loop and log an error when there is none. */
    esp_err_t err = esp_event_loop_create_default();
    if (err == ESP_ERR_INVALID_STATE) return ESP_OK;
    if (err != ESP_OK) return err;
    TaskHandle_t task = xTaskGetHandle("sys_evt");
    if (task) vTaskPrioritySet(task, EXTRA_LINUX_TASK_PRIORITY);
    return ESP_OK;
}
