#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "led_strip.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "extra_led_strip_tcl.h"
#include "io.h"

struct extra_led_strip {
    led_strip_handle_t handle;
    extra_io_worker_t *worker;
    int32_t pin;
    int32_t count;
    bool rgbw;
    atomic_bool busy;
    atomic_uint refs;
};

static pthread_mutex_t pins_lock = PTHREAD_MUTEX_INITIALIZER;
static bool pins[GPIO_NUM_MAX];

static bool claim_pin(int32_t pin)
{
    pthread_mutex_lock(&pins_lock);
    const bool available = !pins[pin];
    if (available) pins[pin] = true;
    pthread_mutex_unlock(&pins_lock);
    return available;
}

static void release_pin(int32_t pin)
{
    pthread_mutex_lock(&pins_lock);
    pins[pin] = false;
    pthread_mutex_unlock(&pins_lock);
}

void dgx_tcl_led_strip_free(dgx_tcl_led_strip_t *strip)
{
    if (atomic_fetch_sub(&strip->refs, 1) != 1) return;
    esp_err_t err = led_strip_del(strip->handle);
    if (err != ESP_OK) ESP_LOGE("tcl_led_strip", "delete strip: %s", esp_err_to_name(err));
    release_pin(strip->pin);
    extra_io_release(strip->worker);
    free(strip);
}

static const led_model_t models[] = {
    [DGX_TCL_LED_STRIP_MODEL_WS2812] = LED_MODEL_WS2812,
    [DGX_TCL_LED_STRIP_MODEL_SK6812] = LED_MODEL_SK6812,
    [DGX_TCL_LED_STRIP_MODEL_WS2811] = LED_MODEL_WS2811,
};

static led_color_component_format_t color_order(dgx_tcl_led_strip_order_t order)
{
    switch (order) {
        case DGX_TCL_LED_STRIP_ORDER_RGB: return LED_STRIP_COLOR_COMPONENT_FMT_RGB;
        case DGX_TCL_LED_STRIP_ORDER_GRBW: return LED_STRIP_COLOR_COMPONENT_FMT_GRBW;
        case DGX_TCL_LED_STRIP_ORDER_RGBW: return LED_STRIP_COLOR_COMPONENT_FMT_RGBW;
        default: return LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    }
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_new(dgx_tcl_call_t *call, int32_t pin, int32_t count, dgx_tcl_led_strip_model_t model,
                                               dgx_tcl_led_strip_order_t order, bool dma)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(pin) || count <= 0)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    if ((unsigned)model >= sizeof models / sizeof models[0] || order > DGX_TCL_LED_STRIP_ORDER_RGBW)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    const led_color_component_format_t format = color_order(order);
    if ((size_t)count > heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / format.format.num_components)
        return extra_error(call, ESP_ERR_NO_MEM);
    dgx_tcl_led_strip_t *strip = calloc(1, sizeof *strip);
    if (!strip) return extra_error(call, ESP_ERR_NO_MEM);
    if (!claim_pin(pin)) {
        free(strip);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    strip->pin = pin;
    strip->count = count;
    const led_strip_config_t config = {
        .strip_gpio_num = pin, .max_leds = count, .led_model = models[model], .color_component_format = format,
    };
    strip->rgbw = config.color_component_format.format.num_components == 4;
    atomic_init(&strip->refs, 1);
    atomic_init(&strip->busy, false);
    const led_strip_rmt_config_t rmt_config = {.clk_src = RMT_CLK_SRC_DEFAULT, .flags.with_dma = dma};
    esp_err_t err = led_strip_new_rmt_device(&config, &rmt_config, &strip->handle);
    if (err == ESP_OK) {
        strip->worker = extra_io_acquire();
        if (!strip->worker) {
            led_strip_del(strip->handle);
            err = ESP_ERR_NO_MEM;
        }
    }
    if (err != ESP_OK) {
        release_pin(pin);
        free(strip);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, strip);
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_count(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *self)
{
    return dgx_tcl_return_int(call, self->count);
}

static esp_err_t check_color(dgx_tcl_led_strip_t *strip, int32_t red, int32_t green, int32_t blue, int32_t white)
{
    if ((uint32_t)red > 255 || (uint32_t)green > 255 || (uint32_t)blue > 255 || (uint32_t)white > 255 ||
        (!strip->rgbw && white)) return ESP_ERR_INVALID_ARG;
    return atomic_load(&strip->busy) ? ESP_ERR_INVALID_STATE : ESP_OK;
}

static esp_err_t set_pixel(dgx_tcl_led_strip_t *strip, int32_t index, int32_t red, int32_t green, int32_t blue, int32_t white)
{
    if (strip->rgbw) return led_strip_set_pixel_rgbw(strip->handle, index, red, green, blue, white);
    return led_strip_set_pixel(strip->handle, index, red, green, blue);
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_set(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *self, int32_t index, int32_t red,
                                               int32_t green, int32_t blue, int32_t white)
{
    if (index < 0 || index >= self->count) return extra_error(call, ESP_ERR_INVALID_ARG);
    esp_err_t err = check_color(self, red, green, blue, white);
    if (err == ESP_OK) err = set_pixel(self, index, red, green, blue, white);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_fill(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *self, int32_t red, int32_t green,
                                                int32_t blue, int32_t white)
{
    esp_err_t err = check_color(self, red, green, blue, white);
    for (int32_t i = 0; err == ESP_OK && i < self->count; ++i)
        err = set_pixel(self, i, red, green, blue, white);
    return err == ESP_OK ? DGX_TCL_OK : extra_error(call, err);
}

static esp_err_t refresh(extra_io_job_t *job)
{
    dgx_tcl_led_strip_t *strip = job->object;
    return job->argument ? led_strip_clear(strip->handle) : led_strip_refresh(strip->handle);
}

/* Runs whether the job ran or was skipped because its script ended. */
static void release_strip_job(void *object)
{
    dgx_tcl_led_strip_t *strip = object;
    atomic_store(&strip->busy, false);
    dgx_tcl_led_strip_free(strip);
}

static dgx_tcl_status_t start_refresh(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *strip, bool clear)
{
    if (call->entry) return extra_io_resume(call);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("LED strip refresh requires a script that can wait"));
    if (atomic_exchange(&strip->busy, true)) return extra_error(call, ESP_ERR_INVALID_STATE);
    extra_io_job_t *job = extra_io_job_new(NULL, 0, 0);
    if (!job) {
        atomic_store(&strip->busy, false);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    job->run = refresh;
    job->release = release_strip_job;
    job->object = strip;
    job->argument = clear;
    atomic_fetch_add(&strip->refs, 1);
    return extra_io_submit(call, strip->worker, job);
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_show(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *self)
{
    return start_refresh(call, self, false);
}

dgx_tcl_status_t dgx_tcl_led_strip_led_strip_clear(dgx_tcl_call_t *call, dgx_tcl_led_strip_t *self)
{
    return start_refresh(call, self, true);
}

dgx_tcl_status_t dgx_tcl_extra_led_strip_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_led_strip_commands, NULL);
}
