#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "uart_speed.h"

static const char *TAG = "uart";

typedef struct {
    int fd; /* -1: nothing is connected */
    SemaphoreHandle_t lock;
    int64_t character; /* the time of one on the line, ns */
    int64_t sent_at;   /* the last byte given to the port has left it */
    int64_t blocked;   /* since when the port takes nothing; 0 it does */
    bool lost;         /* what the port did not take was dropped, and it still takes nothing */
    uint64_t taken;    /* bytes read or flushed */
    uint64_t told;     /* bytes the events have told of */
    QueueHandle_t events;
    SemaphoreHandle_t stopped;
    atomic_bool stopping;
} host_uart_t;

static host_uart_t *uarts[UART_NUM_MAX];

static host_uart_t *get(uart_port_t port)
{
    return port >= 0 && port < UART_NUM_MAX ? uarts[port] : NULL;
}

static void lock(host_uart_t *uart) {xSemaphoreTake(uart->lock, portMAX_DELAY);}
static void unlock(host_uart_t *uart) {xSemaphoreGive(uart->lock);}

/* The adapter was pulled out, or the program at the other end of a pseudo-terminal has ended: a cut wire. */
static void gone(host_uart_t *uart)
{
    ESP_LOGE(TAG, "the serial port is gone: %s", strerror(errno));
    close(uart->fd);
    uart->fd = -1;
}

/* Bytes received and not read yet; under the lock. */
static size_t waiting(host_uart_t *uart)
{
    int count = 0;
    if (uart->fd < 0) return 0;
    if (ioctl(uart->fd, FIONREAD, &count) != 0) {
        gone(uart);
        return 0;
    }
    return count > 0 ? (size_t)count : 0;
}

/* Stands for the interrupt of the receiver: tells of bytes that came since the last event. */
static void event_task(void *arg)
{
    host_uart_t *uart = arg;
    while (!atomic_load(&uart->stopping)) {
        lock(uart);
        uint64_t total = uart->taken + waiting(uart);
        if (total > uart->told) {
            const uart_event_t event = {.type = UART_DATA, .size = (size_t)(total - uart->told)};
            if (xQueueSend(uart->events, &event, 0) == pdTRUE) uart->told = total;
        }
        unlock(uart);
        vTaskDelay(1);
    }
    xSemaphoreGive(uart->stopped);
    vTaskDelete(NULL);
}

static esp_err_t open_port(uart_port_t port, int *fd)
{
    char variable[16];
    snprintf(variable, sizeof variable, "DGX_UART%d", port);
    const char *path = getenv(variable);
    *fd = -1;
    if (!path || !*path) {
        ESP_LOGW(TAG, "UART %d is connected to nothing: %s=/dev/ttyUSB0 in the environment names its serial port", port, variable);
        return ESP_OK;
    }
    do *fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    while (*fd < 0 && errno == EINTR);
    if (*fd >= 0 && isatty(*fd)) {
        ESP_LOGI(TAG, "UART %d is %s", port, path);
        return ESP_OK;
    }
    int error = errno;
    ESP_LOGE(TAG, "%s=%s: %s", variable, path, *fd >= 0 ? "not a serial port" : strerror(error));
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
        return ESP_ERR_INVALID_ARG;
    }
    return error == ENOENT || error == ENXIO || error == ENODEV ? ESP_ERR_NOT_FOUND :
        error == EACCES || error == EPERM ? ESP_ERR_NOT_ALLOWED : ESP_FAIL;
}

static void free_uart(host_uart_t *uart)
{
    if (uart->fd >= 0) close(uart->fd);
    if (uart->events) vQueueDelete(uart->events);
    if (uart->stopped) vSemaphoreDelete(uart->stopped);
    if (uart->lock) vSemaphoreDelete(uart->lock);
    free(uart);
}

esp_err_t uart_driver_install(uart_port_t port, int rx_buffer_size, int tx_buffer_size, int queue_size, QueueHandle_t *queue, int intr_alloc_flags)
{
    (void)intr_alloc_flags;
    if (port < 0 || port >= UART_NUM_MAX || rx_buffer_size <= UART_HW_FIFO_LEN(port) ||
        (tx_buffer_size && tx_buffer_size <= UART_HW_FIFO_LEN(port))) return ESP_ERR_INVALID_ARG;
    if (uarts[port]) return ESP_ERR_INVALID_STATE;
    host_uart_t *uart = calloc(1, sizeof *uart);
    if (!uart) return ESP_ERR_NO_MEM;
    atomic_init(&uart->stopping, false);
    esp_err_t err = open_port(port, &uart->fd);
    if (err == ESP_OK && !(uart->lock = xSemaphoreCreateMutex())) err = ESP_ERR_NO_MEM;
    if (err == ESP_OK && queue_size > 0 && queue) {
        uart->events = xQueueCreate(queue_size, sizeof(uart_event_t));
        uart->stopped = xSemaphoreCreateBinary();
        if (!uart->events || !uart->stopped ||
            xTaskCreate(event_task, "uart_events", 4096, uart, tskIDLE_PRIORITY + 1, NULL) != pdPASS) err = ESP_ERR_NO_MEM;
        else *queue = uart->events;
    }
    if (err != ESP_OK) {
        free_uart(uart);
        return err;
    }
    uarts[port] = uart;
    return ESP_OK;
}

esp_err_t uart_driver_delete(uart_port_t port)
{
    host_uart_t *uart = get(port);
    if (!uart) return ESP_OK;
    if (uart->stopped) {
        atomic_store(&uart->stopping, true);
        xSemaphoreTake(uart->stopped, portMAX_DELAY);
    }
    uarts[port] = NULL;
    free_uart(uart);
    return ESP_OK;
}

bool uart_is_driver_installed(uart_port_t port)
{
    return get(port) != NULL;
}

esp_err_t uart_param_config(uart_port_t port, const uart_config_t *config)
{
    static const tcflag_t sizes[] = {CS5, CS6, CS7, CS8};
    host_uart_t *uart = get(port);
    if (!uart || config->baud_rate <= 0 || (unsigned)config->data_bits >= sizeof sizes / sizeof *sizes) return ESP_ERR_INVALID_ARG;
    int bits = 1 + config->data_bits + 5 + (config->parity != UART_PARITY_DISABLE) + (config->stop_bits == UART_STOP_BITS_2 ? 2 : 1);
    esp_err_t err = ESP_OK;
    lock(uart);
    uart->character = bits * INT64_C(1000000000) / config->baud_rate;
    if (uart->fd >= 0) {
        struct termios line;
        int result = tcgetattr(uart->fd, &line);
        if (result == 0) {
            cfmakeraw(&line);
            line.c_cflag &= ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
            line.c_cflag |= sizes[config->data_bits] | CLOCAL | CREAD;
            if (config->parity != UART_PARITY_DISABLE) line.c_cflag |= PARENB;
            if (config->parity == UART_PARITY_ODD) line.c_cflag |= PARODD;
            if (config->stop_bits == UART_STOP_BITS_2) line.c_cflag |= CSTOPB;
            line.c_cc[VMIN] = line.c_cc[VTIME] = 0;
            result = tcsetattr(uart->fd, TCSANOW, &line);
        }
        if (result == 0) result = host_uart_speed(uart->fd, config->baud_rate);
        if (result != 0) {
            ESP_LOGE(TAG, "UART %d at %d baud: %s", port, config->baud_rate, strerror(errno));
            err = ESP_FAIL;
        } else {
            /* what came before the port was set up */
            tcflush(uart->fd, TCIFLUSH);
        }
    }
    unlock(uart);
    return err;
}

esp_err_t uart_set_pin(uart_port_t port, int tx, int rx, int rts, int cts)
{
    (void)tx, (void)rx, (void)rts, (void)cts;
    return get(port) ? ESP_OK : ESP_FAIL;
}

esp_err_t uart_set_mode(uart_port_t port, uart_mode_t mode)
{
    (void)mode;
    return get(port) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t uart_set_line_inverse(uart_port_t port, uint32_t inverse_mask)
{
    (void)inverse_mask;
    return get(port) ? ESP_OK : ESP_FAIL;
}

esp_err_t uart_set_rx_full_threshold(uart_port_t port, int threshold)
{
    (void)threshold;
    return get(port) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t uart_set_rx_timeout(uart_port_t port, uint8_t symbols)
{
    (void)symbols;
    return get(port) ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t uart_get_buffered_data_len(uart_port_t port, size_t *size)
{
    host_uart_t *uart = get(port);
    if (!uart) return ESP_FAIL;
    lock(uart);
    *size = waiting(uart);
    unlock(uart);
    return ESP_OK;
}

esp_err_t uart_flush_input(uart_port_t port)
{
    host_uart_t *uart = get(port);
    if (!uart) return ESP_FAIL;
    lock(uart);
    uart->taken += waiting(uart);
    if (uart->fd >= 0) tcflush(uart->fd, TCIFLUSH);
    unlock(uart);
    return ESP_OK;
}

int uart_read_bytes(uart_port_t port, void *data, uint32_t length, TickType_t ticks)
{
    (void)ticks;
    host_uart_t *uart = get(port);
    if (!uart) return -1;
    lock(uart);
    ssize_t n = 0;
    if (uart->fd >= 0 && length) {
        do n = read(uart->fd, data, length);
        while (n < 0 && errno == EINTR);
        if (n < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) gone(uart);
            n = 0;
        }
        uart->taken += (uint64_t)n;
    }
    unlock(uart);
    return (int)n;
}

/* As many bytes as the port takes now. A UART sends whether or not anybody listens, while a port may stop taking bytes,
 * a pseudo-terminal that nobody reads for one: after a while they are lost, as on a wire. */
static size_t give(host_uart_t *uart, const uint8_t *data, size_t size)
{
    lock(uart);
    int64_t now = esp_timer_get_time();
    ssize_t n = (ssize_t)size;
    if (uart->fd >= 0 && size) {
        do n = write(uart->fd, data, size);
        while (n < 0 && errno == EINTR);
        if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            gone(uart);
            n = (ssize_t)size;
        } else if (n > 0) {
            uart->blocked = 0;
            uart->lost = false;
        } else {
            n = 0;
            if (!uart->blocked) uart->blocked = now;
            /* a slow line frees the buffer of its driver by hundreds of bytes at a time */
            if (uart->lost || now - uart->blocked > 1000000 + 512 * uart->character / 1000) {
                if (!uart->lost) ESP_LOGW(TAG, "nobody takes the bytes sent, they are lost");
                uart->lost = true;
                n = (ssize_t)size;
            }
        }
    }
    if (uart->sent_at < now) uart->sent_at = now;
    uart->sent_at += (n * uart->character + 999) / 1000;
    unlock(uart);
    return (size_t)n;
}

int uart_tx_chars(uart_port_t port, const char *data, uint32_t length)
{
    host_uart_t *uart = get(port);
    return uart ? (int)give(uart, (const uint8_t *)data, length) : -1;
}

int uart_write_bytes(uart_port_t port, const void *data, size_t size)
{
    host_uart_t *uart = get(port);
    if (!uart) return -1;
    size_t given = 0;
    while (given < size) {
        size_t n = give(uart, (const uint8_t *)data + given, size - given);
        given += n;
        if (!n) vTaskDelay(1);
    }
    return (int)size;
}

esp_err_t uart_wait_tx_done(uart_port_t port, TickType_t ticks)
{
    host_uart_t *uart = get(port);
    if (!uart) return ESP_FAIL;
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        lock(uart);
        int queued = 0;
        /* the time on the line, since an adapter still holds bytes its driver has given away */
        bool done = esp_timer_get_time() >= uart->sent_at &&
            (uart->fd < 0 || uart->lost || ioctl(uart->fd, TIOCOUTQ, &queued) != 0 || queued <= 0);
        unlock(uart);
        if (done) return ESP_OK;
        if (ticks != portMAX_DELAY && xTaskGetTickCount() - start >= ticks) return ESP_ERR_TIMEOUT;
        vTaskDelay(1);
    }
}
