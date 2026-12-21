#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "tinyusb.h"
#include "tinyusb_default_config.h"
#include "class/hid/hid_device.h"
#include "extra_usb_hid_keyboard_tcl.h"

#if CONFIG_TINYUSB_HID_COUNT != 1
#error "The USB keyboard requires CONFIG_TINYUSB_HID_COUNT=1"
#endif

static const uint8_t report_descriptor[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
static const uint8_t configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN, 0, 100),
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_KEYBOARD, sizeof report_descriptor, 0x81, 8, 10),
};
static pthread_mutex_t keyboard_lock = PTHREAD_MUTEX_INITIALIZER;
static bool keyboard_in_use;
static atomic_bool release_pending;

struct dgx_tcl_usb_hid_keyboard {
    unsigned refs;
    bool busy;
    bool closing;
};

typedef struct {
    uint8_t modifiers;
    uint8_t keys[6];
} keyboard_report_t;

typedef struct {
    dgx_tcl_usb_hid_keyboard_t *keyboard;
    int64_t deadline;
    size_t count;
    size_t sent;
    keyboard_report_t reports[];
} keyboard_send_t;

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance)
{
    return report_descriptor;
}

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t *buffer, uint16_t size)
{
    return 0;
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t report_type, uint8_t const *buffer, uint16_t size)
{
}

static void send_release(void)
{
    if (atomic_load(&release_pending) && tud_hid_ready() && tud_hid_keyboard_report(0, 0, NULL))
        atomic_store(&release_pending, false);
}

void tud_hid_report_complete_cb(uint8_t instance, uint8_t const *report, uint16_t size)
{
    send_release();
}

static void release_keyboard(dgx_tcl_usb_hid_keyboard_t *keyboard)
{
    if (--keyboard->refs == 0) free(keyboard);
}

void dgx_tcl_usb_hid_keyboard_free(dgx_tcl_usb_hid_keyboard_t *keyboard)
{
    keyboard->closing = true;
    pthread_mutex_lock(&keyboard_lock);
    atomic_store(&release_pending, true);
    send_release();
    esp_err_t err = tinyusb_driver_uninstall();
    if (err == ESP_OK) keyboard_in_use = false;
    else ESP_LOGE("tcl_usb_hid_keyboard", "uninstall: %s", esp_err_to_name(err));
    pthread_mutex_unlock(&keyboard_lock);
    release_keyboard(keyboard);
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_new(dgx_tcl_call_t *call)
{
    pthread_mutex_lock(&keyboard_lock);
    if (keyboard_in_use || tud_inited()) {
        pthread_mutex_unlock(&keyboard_lock);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    dgx_tcl_usb_hid_keyboard_t *keyboard = calloc(1, sizeof *keyboard);
    if (!keyboard) {
        pthread_mutex_unlock(&keyboard_lock);
        return extra_error(call, ESP_ERR_NO_MEM);
    }
    keyboard->refs = 1;
    tinyusb_config_t config = TINYUSB_DEFAULT_CONFIG();
    config.descriptor.full_speed_config = configuration;
#if TUD_OPT_HIGH_SPEED
    config.descriptor.high_speed_config = configuration;
#endif
    atomic_store(&release_pending, false);
    esp_err_t err = tinyusb_driver_install(&config);
    if (err == ESP_OK) keyboard_in_use = true;
    pthread_mutex_unlock(&keyboard_lock);
    if (err != ESP_OK) {
        free(keyboard);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, keyboard);
}

static void finish(dgx_tcl_call_t *call, bool failed)
{
    keyboard_send_t *send = (keyboard_send_t *)call->state;
    if (!send) return;
    if (failed && !send->keyboard->closing) {
        atomic_store(&release_pending, true);
        send_release();
    }
    send->keyboard->busy = false;
    release_keyboard(send->keyboard);
    free(send);
    call->state = 0;
}

static dgx_tcl_status_t resume(dgx_tcl_call_t *call)
{
    keyboard_send_t *send = (keyboard_send_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        finish(call, true);
        return DGX_TCL_OK;
    }
    if (send->keyboard->closing) {
        finish(call, true);
        return extra_error(call, ESP_ERR_INVALID_STATE);
    }
    send_release();
    if (!atomic_load(&release_pending) && tud_hid_ready()) {
        if (send->sent == send->count) {
            finish(call, false);
            return DGX_TCL_OK;
        }
        const keyboard_report_t *report = &send->reports[send->sent];
        if (tud_hid_keyboard_report(0, report->modifiers, report->keys)) ++send->sent;
    }
    if (esp_timer_get_time() >= send->deadline) {
        finish(call, true);
        return extra_error(call, ESP_ERR_TIMEOUT);
    }
    return dgx_tcl_wait_ms(call, 1);
}

static dgx_tcl_status_t start(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self, const keyboard_report_t *reports,
    size_t count, int32_t timeout)
{
    if (timeout <= 0 || count > (SIZE_MAX - sizeof(keyboard_send_t)) / sizeof(keyboard_report_t)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!count) return DGX_TCL_OK;
    if (self->busy) return extra_error(call, ESP_ERR_INVALID_STATE);
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("USB keyboard reports require a script that can wait"));
    keyboard_send_t *send = calloc(1, sizeof *send + count * sizeof *reports);
    if (!send) return extra_error(call, ESP_ERR_NO_MEM);
    send->keyboard = self;
    send->deadline = esp_timer_get_time() + (int64_t)timeout * 1000;
    send->count = count;
    memcpy(send->reports, reports, count * sizeof *reports);
    self->busy = true;
    self->refs++;
    call->state = (uintptr_t)send;
    return resume(call);
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_ready(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self)
{
    return dgx_tcl_return_bool(call, !self->busy && !atomic_load(&release_pending) && tud_hid_ready());
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_report(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self,
    dgx_tcl_list_t keys, int32_t modifiers, int32_t timeout)
{
    if (call->entry) return resume(call);
    size_t count = dgx_tcl_list_count(keys);
    if (count > 6 || modifiers < 0 || modifiers > UINT8_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    keyboard_report_t report = {.modifiers = modifiers};
    for (size_t i = 0; i < count; ++i) {
        int32_t key;
        if (dgx_tcl_list_int(call, keys, i, &key) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (key < 0 || key > UINT8_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
        report.keys[i] = key;
    }
    return start(call, self, &report, 1, timeout);
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_tap(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self,
    int32_t key, int32_t modifiers, int32_t timeout)
{
    if (call->entry) return resume(call);
    if (key <= 0 || key > UINT8_MAX || modifiers < 0 || modifiers > UINT8_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    const keyboard_report_t reports[2] = {{.modifiers = modifiers, .keys = {key}}, {0}};
    return start(call, self, reports, 2, timeout);
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_text(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self,
    dgx_tcl_str_t text, int32_t timeout)
{
    if (call->entry) return resume(call);
    static const uint8_t ascii[128][2] = {HID_ASCII_TO_KEYCODE};
    if (text.len > SIZE_MAX / (2 * sizeof(keyboard_report_t))) return extra_error(call, ESP_ERR_INVALID_SIZE);
    keyboard_report_t *reports = text.len ? calloc(2 * text.len, sizeof *reports) : NULL;
    if (text.len && !reports) return extra_error(call, ESP_ERR_NO_MEM);
    for (size_t i = 0; i < text.len; ++i) {
        unsigned ch = (uint8_t)text.text[i];
        if (ch >= 128 || !ascii[ch][1]) {
            free(reports);
            return extra_error(call, ESP_ERR_INVALID_ARG);
        }
        reports[2 * i].modifiers = ascii[ch][0] ? KEYBOARD_MODIFIER_LEFTSHIFT : 0;
        reports[2 * i].keys[0] = ascii[ch][1];
    }
    dgx_tcl_status_t status = start(call, self, reports, text.len * 2, timeout);
    free(reports);
    return status;
}

dgx_tcl_status_t dgx_tcl_usb_hid_keyboard_usb_hid_keyboard_release(dgx_tcl_call_t *call, dgx_tcl_usb_hid_keyboard_t *self, int32_t timeout)
{
    if (call->entry) return resume(call);
    const keyboard_report_t report = {0};
    return start(call, self, &report, 1, timeout);
}

dgx_tcl_status_t dgx_tcl_extra_usb_hid_keyboard_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_usb_hid_keyboard_commands, NULL);
}
