#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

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

struct in_addr host_own_address(void)
{
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons(9)};
    socklen_t size = sizeof address;
    struct in_addr own = {.s_addr = htonl(INADDR_LOOPBACK)};
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return own;
    /* connect() of a UDP socket only chooses the route and sends nothing; 192.0.2.1 is an address for documentation */
    address.sin_addr.s_addr = htonl(0xc0000201);
    if (connect(fd, (struct sockaddr *)&address, sizeof address) == 0 &&
        getsockname(fd, (struct sockaddr *)&address, &size) == 0) own = address.sin_addr;
    close(fd);
    return own;
}
