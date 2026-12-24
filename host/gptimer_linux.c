#include "driver/gptimer.h"

#include <stdlib.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hal/ledc_ll.h"
#include "io.h"
#include "sound.h"

enum {
    BLOCK = 256,
    /* calls between two ticks of FreeRTOS: pwm_audio fills its ring of 2048 samples once a tick */
    BURST = 1024,
    MIDDLE = 128, /* the duty of silence, of 8 bits */
};

struct gptimer_linux {
    uint32_t resolution;
    uint64_t period; /* ticks of the timer */
    gptimer_alarm_cb_t callback;
    void *context;
    bool enabled;
    bool running;
    bool closing;
    uint32_t rate; /* of the sound */
    sound_t *sound;
    TaskHandle_t task;
    SemaphoreHandle_t lock;  /* held while the callback is called */
    SemaphoreHandle_t ended; /* the task */
};

static void burst(struct gptimer_linux *timer)
{
    const gptimer_alarm_event_data_t event = {.count_value = timer->period, .alarm_value = timer->period};
    size_t waiting = host_sound_waiting(timer->sound), count = 0;
    if (waiting < host_sound_ahead(timer->sound)) count = host_sound_ahead(timer->sound) - waiting;
    if (count > BURST) count = BURST;
    while (count) {
        int16_t samples[BLOCK];
        const size_t part = count < BLOCK ? count : BLOCK;
        for (size_t i = 0; i < part; ++i) {
            ledc_linux_duty = MIDDLE;
            timer->callback(timer, &event, timer->context);
            samples[i] = ((int)ledc_linux_duty - MIDDLE) * 256;
        }
        host_sound_put(timer->sound, samples, part);
        count -= part;
    }
}

static void timer_task(void *arg)
{
    struct gptimer_linux *timer = arg;
    while (!timer->closing) {
        xSemaphoreTake(timer->lock, portMAX_DELAY);
        const bool running = timer->running;
        if (running) burst(timer);
        xSemaphoreGive(timer->lock);
        if (running) vTaskDelay(1);
        else ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
    xSemaphoreGive(timer->ended);
    vTaskDelete(NULL);
}

static void free_timer(struct gptimer_linux *timer)
{
    host_sound_close(timer->sound);
    if (timer->lock) vSemaphoreDelete(timer->lock);
    if (timer->ended) vSemaphoreDelete(timer->ended);
    free(timer);
}

esp_err_t gptimer_new_timer(const gptimer_config_t *config, gptimer_handle_t *made)
{
    if (!config->resolution_hz) return ESP_ERR_INVALID_ARG;
    struct gptimer_linux *timer = calloc(1, sizeof *timer);
    if (!timer) return ESP_ERR_NO_MEM;
    timer->resolution = config->resolution_hz;
    timer->lock = xSemaphoreCreateMutex();
    timer->ended = xSemaphoreCreateBinary();
    if (!timer->lock || !timer->ended ||
        xTaskCreate(timer_task, "gptimer", 8192, timer, EXTRA_LINUX_TASK_PRIORITY, &timer->task) != pdPASS) {
        free_timer(timer);
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI("linux", "the PWM audio sounds on the computer instead");
    *made = timer;
    return ESP_OK;
}

esp_err_t gptimer_del_timer(gptimer_handle_t timer)
{
    if (timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->closing = true;
    xTaskNotifyGive(timer->task);
    xSemaphoreTake(timer->ended, portMAX_DELAY);
    free_timer(timer);
    return ESP_OK;
}

esp_err_t gptimer_register_event_callbacks(gptimer_handle_t timer, const gptimer_event_callbacks_t *callbacks, void *context)
{
    if (timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->callback = callbacks->on_alarm;
    timer->context = context;
    return ESP_OK;
}

esp_err_t gptimer_get_resolution(gptimer_handle_t timer, uint32_t *resolution)
{
    *resolution = timer->resolution;
    return ESP_OK;
}

esp_err_t gptimer_set_raw_count(gptimer_handle_t timer, uint64_t count)
{
    return ESP_OK;
}

esp_err_t gptimer_set_alarm_action(gptimer_handle_t timer, const gptimer_alarm_config_t *alarm)
{
    if (!alarm->alarm_count) return ESP_ERR_INVALID_ARG;
    timer->period = alarm->alarm_count;
    return ESP_OK;
}

esp_err_t gptimer_enable(gptimer_handle_t timer)
{
    if (timer->enabled) return ESP_ERR_INVALID_STATE;
    timer->enabled = true;
    return ESP_OK;
}

esp_err_t gptimer_disable(gptimer_handle_t timer)
{
    if (!timer->enabled || timer->running) return ESP_ERR_INVALID_STATE;
    timer->enabled = false;
    return ESP_OK;
}

esp_err_t gptimer_start(gptimer_handle_t timer)
{
    if (!timer->enabled || timer->running || !timer->callback || !timer->period) return ESP_ERR_INVALID_STATE;
    const uint32_t rate = (timer->resolution + timer->period / 2) / timer->period;
    if (timer->sound && timer->rate != rate) {
        host_sound_close(timer->sound);
        timer->sound = NULL;
    }
    if (!timer->sound && !(timer->sound = host_sound_open(rate, 1))) return ESP_ERR_NO_MEM;
    timer->rate = rate;
    xSemaphoreTake(timer->lock, portMAX_DELAY);
    timer->running = true;
    xSemaphoreGive(timer->lock);
    xTaskNotifyGive(timer->task);
    return ESP_OK;
}

esp_err_t gptimer_stop(gptimer_handle_t timer)
{
    if (!timer->running) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(timer->lock, portMAX_DELAY);
    timer->running = false;
    xSemaphoreGive(timer->lock);
    host_sound_finish(timer->sound);
    return ESP_OK;
}
