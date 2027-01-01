/* JPEG pictures from a sensor on the parallel camera port, through espressif/esp32-camera. The driver serves one
 * camera at a time. Its frames lie in PSRAM, and a picture is copied out of its frame into a value of the script. */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_camera.h"
#include "esp_timer.h"
#include "extra_camera_tcl.h"
#include "pwm_priv.h"

enum { DATA_PINS = 8, MAX_FRAMES = 4, MIN_QUALITY = 1, MAX_QUALITY = 63, FINE_QUALITY = 10, MAX_LEVEL = 2 };

struct dgx_tcl_camera {
    dgx_tcl_pwm_t *clock;
    unsigned refs;
    bool started;
    bool busy;
    bool closing;
    bool newest; /* the driver keeps the last frame ready, in place of the first one since the last capture */
};

typedef struct {
    dgx_tcl_camera_t *camera;
    int64_t since;
    int64_t deadline;
} capture_t;

static const framesize_t sizes[] = {
    [DGX_TCL_CAMERA_SIZE_96X96] = FRAMESIZE_96X96,
    [DGX_TCL_CAMERA_SIZE_160X120] = FRAMESIZE_QQVGA,
    [DGX_TCL_CAMERA_SIZE_240X240] = FRAMESIZE_240X240,
    [DGX_TCL_CAMERA_SIZE_320X240] = FRAMESIZE_QVGA,
    [DGX_TCL_CAMERA_SIZE_400X296] = FRAMESIZE_CIF,
    [DGX_TCL_CAMERA_SIZE_480X320] = FRAMESIZE_HVGA,
    [DGX_TCL_CAMERA_SIZE_640X480] = FRAMESIZE_VGA,
    [DGX_TCL_CAMERA_SIZE_800X600] = FRAMESIZE_SVGA,
    [DGX_TCL_CAMERA_SIZE_1024X768] = FRAMESIZE_XGA,
    [DGX_TCL_CAMERA_SIZE_1280X720] = FRAMESIZE_HD,
    [DGX_TCL_CAMERA_SIZE_1280X1024] = FRAMESIZE_SXGA,
    [DGX_TCL_CAMERA_SIZE_1600X1200] = FRAMESIZE_UXGA,
    [DGX_TCL_CAMERA_SIZE_1920X1080] = FRAMESIZE_FHD,
    [DGX_TCL_CAMERA_SIZE_2048X1536] = FRAMESIZE_QXGA,
    [DGX_TCL_CAMERA_SIZE_2560X1440] = FRAMESIZE_QHD,
    [DGX_TCL_CAMERA_SIZE_2560X1920] = FRAMESIZE_QSXGA,
};

static pthread_mutex_t camera_lock = PTHREAD_MUTEX_INITIALIZER;
static bool camera_in_use;

static bool take_camera(void)
{
    pthread_mutex_lock(&camera_lock);
    const bool taken = !camera_in_use;
    camera_in_use = true;
    pthread_mutex_unlock(&camera_lock);
    return taken;
}

static void release_camera(dgx_tcl_camera_t *self)
{
    if (--self->refs) return;
    if (self->started) esp_camera_deinit();
    if (self->clock) dgx_tcl_pwm_free(self->clock);
    free(self);
    pthread_mutex_lock(&camera_lock);
    camera_in_use = false;
    pthread_mutex_unlock(&camera_lock);
}

void dgx_tcl_camera_free(dgx_tcl_camera_t *self)
{
    self->closing = true;
    release_camera(self);
}

/* Each pin is one of the chip and is named once; an optional one may be -1. */
static bool take_pin(uint64_t *used, int32_t pin, bool output, bool optional)
{
    if (pin == -1 && optional) return true;
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_GPIO(pin) || (output && !GPIO_IS_VALID_OUTPUT_GPIO(pin)) ||
        (*used >> pin & 1)) return false;
    *used |= UINT64_C(1) << pin;
    return true;
}

static esp_err_t start_camera(dgx_tcl_camera_t *self, const camera_config_t *config, int32_t clock_pin, bool mirror, bool flip)
{
    /* The clock comes from the PWM channels of the component, so that no pwm object takes the same one. */
    esp_err_t err = clock_pin < 0 ? ESP_OK : extra_pwm_open(&self->clock, clock_pin, -1, -1, config->xclk_freq_hz, 1, 50.0f);
    if (err == ESP_OK) err = esp_camera_init(config);
    if (err != ESP_OK) return err > ESP_ERR_CAMERA_BASE && err <= ESP_ERR_CAMERA_NOT_SUPPORTED ? ESP_FAIL : err;
    self->started = true;
    sensor_t *sensor = esp_camera_sensor_get();
    /* the driver takes the largest size of the sensor in place of a larger one */
    if (sensor->status.framesize != config->frame_size) return ESP_ERR_NOT_SUPPORTED;
    if (mirror && sensor->set_hmirror(sensor, 1) != 0) return ESP_ERR_NOT_SUPPORTED;
    if (flip && sensor->set_vflip(sensor, 1) != 0) return ESP_ERR_NOT_SUPPORTED;
    return ESP_OK;
}

dgx_tcl_status_t dgx_tcl_camera_camera_new(dgx_tcl_call_t *call, dgx_tcl_list_t data, int32_t vsync, int32_t href, int32_t pclk,
    int32_t sda, int32_t scl, int32_t xclk, int32_t pwdn, int32_t reset, int32_t frequency, dgx_tcl_camera_size_t size,
    int32_t quality, int32_t frames, bool mirror, bool flip)
{
    int32_t pins[DATA_PINS];
    uint64_t used = 0;
    if (dgx_tcl_list_count(data) != DATA_PINS) return extra_error(call, ESP_ERR_INVALID_ARG);
    bool valid = true;
    for (size_t i = 0; i < DATA_PINS; ++i) {
        const dgx_tcl_status_t status = dgx_tcl_list_int(call, data, i, &pins[i]);
        if (status != DGX_TCL_OK) return status;
        valid = valid && take_pin(&used, pins[i], false, false);
    }
    if (!valid || !take_pin(&used, vsync, false, false) || !take_pin(&used, href, false, false) || !take_pin(&used, pclk, false, false) ||
        !take_pin(&used, sda, true, false) || !take_pin(&used, scl, true, false) || !take_pin(&used, xclk, true, true) ||
        !take_pin(&used, pwdn, true, true) || !take_pin(&used, reset, true, true) || frequency <= 0 || quality < MIN_QUALITY ||
        quality > MAX_QUALITY || frames < 1 || frames > MAX_FRAMES) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!take_camera()) return extra_error(call, ESP_ERR_INVALID_STATE);
    dgx_tcl_camera_t *self = calloc(1, sizeof *self);
    if (!self) {
        pthread_mutex_lock(&camera_lock);
        camera_in_use = false;
        pthread_mutex_unlock(&camera_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    self->refs = 1;
    self->newest = frames > 1;
    /* A frame that does not fit in its buffer is lost. Bytes of a fifth of the pixels hold a picture of common quality,
     * and a fine one needs more. */
    const size_t pixels = (size_t)resolution[sizes[size]].width * resolution[sizes[size]].height;
    const camera_config_t config = {
        .pin_pwdn = pwdn, .pin_reset = reset, .pin_xclk = -1, .pin_sccb_sda = sda, .pin_sccb_scl = scl,
        .pin_d0 = pins[0], .pin_d1 = pins[1], .pin_d2 = pins[2], .pin_d3 = pins[3],
        .pin_d4 = pins[4], .pin_d5 = pins[5], .pin_d6 = pins[6], .pin_d7 = pins[7],
        .pin_vsync = vsync, .pin_href = href, .pin_pclk = pclk, .xclk_freq_hz = frequency,
        .pixel_format = PIXFORMAT_JPEG, .frame_size = sizes[size], .jpeg_quality = quality, .fb_count = frames,
        .fb_location = CAMERA_FB_IN_PSRAM, .grab_mode = frames > 1 ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY,
        .jpeg_buffer_size = quality < FINE_QUALITY ? pixels / 2 : pixels / 5,
    };
    const esp_err_t err = start_camera(self, &config, xclk, mirror, flip);
    if (err != ESP_OK) {
        release_camera(self);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, self);
}

static void finish_capture(dgx_tcl_call_t *call)
{
    capture_t *capture = (capture_t *)call->state;
    if (!capture) return;
    call->state = 0;
    capture->camera->busy = false;
    release_camera(capture->camera);
    free(capture);
}

/* The next frame, or NULL while there is none. With one frame buffer the driver fills it as soon as it is free, and the
 * frame may be as old as the last capture: that one is given back, and the next one is waited for. */
static camera_fb_t *next_frame(const dgx_tcl_camera_t *self, int64_t since)
{
    if (!esp_camera_available_frames()) return NULL;
    camera_fb_t *frame = esp_camera_fb_get();
    if (!frame || self->newest) return frame;
    if ((int64_t)frame->timestamp.tv_sec * 1000000 + frame->timestamp.tv_usec >= since) return frame;
    esp_camera_fb_return(frame);
    return NULL;
}

dgx_tcl_status_t dgx_tcl_camera_camera_capture(dgx_tcl_call_t *call, dgx_tcl_camera_t *self, int32_t timeout)
{
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        finish_capture(call);
        return DGX_TCL_OK;
    }
    if (!call->entry) {
        if (timeout < -1) return extra_error(call, ESP_ERR_INVALID_ARG);
        if (self->busy) return extra_error(call, ESP_ERR_INVALID_STATE);
        if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("a camera capture requires a script that can wait"));
        capture_t *capture = malloc(sizeof *capture);
        if (!capture) return extra_error(call, ESP_ERR_NO_MEM);
        const int64_t now = esp_timer_get_time();
        *capture = (capture_t){.camera = self, .since = now, .deadline = timeout < 0 ? INT64_MAX : now + (int64_t)timeout * 1000};
        self->refs++;
        self->busy = true;
        call->state = (uintptr_t)capture;
    }
    const capture_t *capture = (const capture_t *)call->state;
    dgx_tcl_camera_t *camera = capture->camera;
    dgx_tcl_status_t status;
    camera_fb_t *frame = NULL;
    if (camera->closing) status = extra_error(call, ESP_ERR_INVALID_STATE);
    else if ((frame = next_frame(camera, capture->since))) {
        status = dgx_tcl_return_bytes(call, frame->buf, frame->len);
        esp_camera_fb_return(frame);
    } else if (esp_timer_get_time() < capture->deadline) return dgx_tcl_wait_ms(call, 1);
    else status = extra_error(call, ESP_ERR_TIMEOUT);
    finish_capture(call);
    return status;
}

static dgx_tcl_status_t setting_result(dgx_tcl_call_t *call, int result)
{
    return result == 0 ? DGX_TCL_OK : extra_error(call, ESP_ERR_NOT_SUPPORTED);
}

dgx_tcl_status_t dgx_tcl_camera_camera_quality(dgx_tcl_call_t *call, dgx_tcl_camera_t *self, int32_t value)
{
    if (value < MIN_QUALITY || value > MAX_QUALITY) return extra_error(call, ESP_ERR_INVALID_ARG);
    sensor_t *sensor = esp_camera_sensor_get();
    return setting_result(call, sensor->set_quality(sensor, value));
}

dgx_tcl_status_t dgx_tcl_camera_camera_adjust(dgx_tcl_call_t *call, dgx_tcl_camera_t *self, dgx_tcl_camera_what_t what, int32_t level)
{
    if (level < -MAX_LEVEL || level > MAX_LEVEL) return extra_error(call, ESP_ERR_INVALID_ARG);
    sensor_t *sensor = esp_camera_sensor_get();
    switch (what) {
        case DGX_TCL_CAMERA_WHAT_BRIGHTNESS: return setting_result(call, sensor->set_brightness(sensor, level));
        case DGX_TCL_CAMERA_WHAT_CONTRAST: return setting_result(call, sensor->set_contrast(sensor, level));
        case DGX_TCL_CAMERA_WHAT_SATURATION: return setting_result(call, sensor->set_saturation(sensor, level));
        default: return setting_result(call, sensor->set_ae_level(sensor, level));
    }
}

dgx_tcl_status_t dgx_tcl_camera_camera_sensor(dgx_tcl_call_t *call, dgx_tcl_camera_t *self)
{
    sensor_t *sensor = esp_camera_sensor_get();
    const camera_sensor_info_t *info = esp_camera_sensor_get_info(&sensor->id);
    return info ? dgx_tcl_return_str(call, info->name, strlen(info->name)) : extra_error(call, ESP_ERR_NOT_FOUND);
}

dgx_tcl_status_t dgx_tcl_camera_camera_size(dgx_tcl_call_t *call, dgx_tcl_camera_t *self)
{
    const resolution_info_t *size = &resolution[esp_camera_sensor_get()->status.framesize];
    const dgx_tcl_status_t status = dgx_tcl_append_int(call, size->width);
    return status == DGX_TCL_OK ? dgx_tcl_append_int(call, size->height) : status;
}

dgx_tcl_status_t dgx_tcl_extra_camera_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_camera_commands, NULL);
}
