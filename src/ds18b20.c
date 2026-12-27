/* DS18B20 thermometers on a 1-Wire line. The line works in the task of the component; while the sensors measure, up to
 * 750 ms, neither that task nor the interpreter waits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_timer.h"
#include "extra_ds18b20_tcl.h"
#include "io.h"
#include "onewire.h"

#define ROM_SIZE 8
#define SCRATCHPAD_SIZE 9
#define DEVICES_MAX 64
#define READ_ATTEMPTS 3

enum {
    SEARCH_ROM = 0xf0,
    MATCH_ROM = 0x55,
    SKIP_ROM = 0xcc,
    CONVERT = 0x44,
    WRITE_SCRATCHPAD = 0x4e,
    READ_SCRATCHPAD = 0xbe,
};

struct dgx_tcl_ds18b20 {
    extra_io_worker_t *worker;
    atomic_uint refs;
    int pin;
    int resolution;
    bool busy; /* only the task of the interpreter looks at it */
};

typedef enum {
    SEARCH,
    READ_ONE,
    READ_ALL
} action_t;

/* A job that measures runs twice: it starts the conversion, and after a pause of the script reads the results. */
typedef struct {
    action_t action;
    bool converting;
    bool addressed;
    int64_t ready;
    unsigned count;
    uint8_t rom[DEVICES_MAX][ROM_SIZE];
    int16_t raw[DEVICES_MAX];
} measure_t;

void dgx_tcl_ds18b20_free(dgx_tcl_ds18b20_t *sensor)
{
    if (atomic_fetch_sub(&sensor->refs, 1) != 1) return;
    extra_onewire_close(sensor->pin);
    extra_io_release(sensor->worker);
    free(sensor);
}

dgx_tcl_status_t dgx_tcl_ds18b20_ds18b20_new(dgx_tcl_call_t *call, int32_t pin, int32_t resolution, bool pullup)
{
    if (pin < 0 || pin >= GPIO_NUM_MAX || !GPIO_IS_VALID_OUTPUT_GPIO(pin) || resolution < 9 || resolution > 12)
        return extra_error(call, ESP_ERR_INVALID_ARG);
    dgx_tcl_ds18b20_t *sensor = calloc(1, sizeof *sensor);
    if (!sensor) return extra_error(call, ESP_ERR_NO_MEM);
    atomic_init(&sensor->refs, 1);
    sensor->pin = pin;
    sensor->resolution = resolution;
    sensor->worker = extra_io_acquire();
    esp_err_t err = sensor->worker ? extra_onewire_open(pin, pullup) : ESP_ERR_NO_MEM;
    if (err != ESP_OK) {
        if (sensor->worker) extra_io_release(sensor->worker);
        free(sensor);
        return extra_error(call, err);
    }
    return dgx_tcl_return_instance(call, sensor);
}

/* ---- The line, in the task of the component ---- */

static esp_err_t reset(int pin)
{
    bool present;
    esp_err_t err = extra_onewire_reset(pin, &present);
    if (err == ESP_OK && !present) err = ESP_ERR_NOT_FOUND;
    return err;
}

static void write_byte(int pin, uint8_t byte)
{
    for (int i = 0; i < 8; ++i) extra_onewire_write_bit(pin, byte >> i & 1);
}

static uint8_t read_byte(int pin)
{
    uint8_t byte = 0;
    for (int i = 0; i < 8; ++i) byte |= extra_onewire_read_bit(pin) << i;
    return byte;
}

static uint8_t crc8(const uint8_t *data, size_t size)
{
    uint8_t crc = 0;
    while (size--) {
        crc ^= *data++;
        for (int i = 0; i < 8; ++i) crc = crc & 1 ? crc >> 1 ^ 0x8c : crc >> 1;
    }
    return crc;
}

/* A sensor by its address, or every one on the line. */
static esp_err_t choose(int pin, const uint8_t *rom)
{
    esp_err_t err = reset(pin);
    if (err != ESP_OK) return err;
    write_byte(pin, rom ? MATCH_ROM : SKIP_ROM);
    for (int i = 0; rom && i < ROM_SIZE; ++i) write_byte(pin, rom[i]);
    return ESP_OK;
}

/* The walk over the tree of the addresses: each pass takes the other branch at the last fork where it had gone to 0. */
static esp_err_t search(int pin, uint8_t rom[][ROM_SIZE], unsigned *count)
{
    uint8_t address[ROM_SIZE] = {0};
    int last_fork = -1;
    *count = 0;
    do {
        esp_err_t err = reset(pin);
        if (err != ESP_OK) return err == ESP_ERR_NOT_FOUND && !*count ? ESP_OK : err;
        write_byte(pin, SEARCH_ROM);
        int fork = -1;
        for (int i = 0; i < ROM_SIZE * 8; ++i) {
            bool bit = extra_onewire_read_bit(pin);
            bool complement = extra_onewire_read_bit(pin);
            if (bit && complement) return ESP_ERR_INVALID_RESPONSE;
            if (!bit && !complement) {
                bit = i == last_fork || (i < last_fork && (address[i / 8] >> i % 8 & 1));
                if (!bit) fork = i;
            }
            if (bit) address[i / 8] |= 1u << i % 8;
            else address[i / 8] &= ~(1u << i % 8);
            extra_onewire_write_bit(pin, bit);
        }
        if (!address[0] || crc8(address, ROM_SIZE)) return ESP_ERR_INVALID_CRC;
        if (*count == DEVICES_MAX) return ESP_ERR_INVALID_SIZE;
        memcpy(rom[(*count)++], address, ROM_SIZE);
        last_fork = fork;
    } while (last_fork >= 0);
    return ESP_OK;
}

/* A noise on the line spoils one reading; the next is likely good. */
static esp_err_t search_again(int pin, measure_t *measure)
{
    esp_err_t err = ESP_FAIL;
    for (int i = 0; i < READ_ATTEMPTS && err != ESP_OK; ++i) err = search(pin, measure->rom, &measure->count);
    return err;
}

/* The DS18B20, the DS1822 and the DS28EA00 have one layout of the scratchpad. */
static bool thermometer(const uint8_t *rom)
{
    return rom[0] == 0x28 || rom[0] == 0x22 || rom[0] == 0x42;
}

static esp_err_t convert(int pin, const uint8_t *rom, int resolution)
{
    esp_err_t err = choose(pin, rom);
    if (err != ESP_OK) return err;
    write_byte(pin, WRITE_SCRATCHPAD);
    /* the limits of an alarm nobody asks for, as the sensor leaves the factory, and the resolution */
    write_byte(pin, 0x4b);
    write_byte(pin, 0x46);
    write_byte(pin, (resolution - 9) << 5 | 0x1f);
    err = choose(pin, rom);
    if (err == ESP_OK) write_byte(pin, CONVERT);
    return err;
}

static esp_err_t read_raw(int pin, const uint8_t *rom, int16_t *raw)
{
    esp_err_t err = ESP_FAIL;
    for (int attempt = 0; attempt < READ_ATTEMPTS && err != ESP_OK; ++attempt) {
        err = choose(pin, rom);
        if (err != ESP_OK) continue;
        write_byte(pin, READ_SCRATCHPAD);
        uint8_t data[SCRATCHPAD_SIZE];
        bool silent = true;
        for (int i = 0; i < SCRATCHPAD_SIZE; ++i) {
            data[i] = read_byte(pin);
            silent = silent && data[i] == 0xff;
        }
        /* nobody has this address; a line of zeros has a good checksum but not the ones of the configuration */
        if (silent) err = ESP_ERR_NOT_FOUND;
        else if (crc8(data, sizeof data) || (data[4] & 0x9f) != 0x1f) err = ESP_ERR_INVALID_CRC;
        /* the bits below the resolution are not defined */
        else *raw = (int16_t)((data[1] << 8 | data[0]) & ~((1 << (3 - (data[4] >> 5 & 3))) - 1));
    }
    return err;
}

static esp_err_t run(extra_io_job_t *job)
{
    dgx_tcl_ds18b20_t *sensor = job->object;
    measure_t *measure = (measure_t *)job->data;
    int pin = sensor->pin;
    if (measure->action == SEARCH) return search_again(pin, measure);
    const uint8_t *one = measure->addressed ? measure->rom[0] : NULL;
    if (measure->converting) {
        for (unsigned i = 0; i < measure->count; ++i) {
            esp_err_t err = read_raw(pin, measure->action == READ_ONE ? one : measure->rom[i], &measure->raw[i]);
            if (err != ESP_OK) return err;
        }
        measure->converting = false;
        return ESP_OK;
    }
    if (measure->action == READ_ALL) {
        esp_err_t err = search_again(pin, measure);
        if (err != ESP_OK) return err;
        unsigned count = 0;
        for (unsigned i = 0; i < measure->count; ++i) {
            if (thermometer(measure->rom[i])) memmove(measure->rom[count++], measure->rom[i], ROM_SIZE);
        }
        measure->count = count;
        if (!count) return ESP_OK;
    }
    esp_err_t err = convert(pin, one, sensor->resolution);
    if (err != ESP_OK) return err;
    /* 93.75 ms for 9 bits, twice as long for each bit more; the clock of a sensor may be slow */
    measure->ready = esp_timer_get_time() + (INT64_C(98000) << (sensor->resolution - 9));
    measure->converting = true;
    return ESP_OK;
}

/* ---- The commands ---- */

static dgx_tcl_status_t append_address(dgx_tcl_call_t *call, const uint8_t *rom)
{
    char text[ROM_SIZE * 2 + 1];
    for (int i = 0; i < ROM_SIZE; ++i) snprintf(text + i * 2, 3, "%02x", rom[i]);
    return dgx_tcl_append_str(call, text, ROM_SIZE * 2);
}

static dgx_tcl_status_t give(dgx_tcl_call_t *call, extra_io_job_t *job)
{
    const measure_t *measure = (const measure_t *)job->data;
    if (measure->action == READ_ONE) return dgx_tcl_return_float(call, measure->raw[0] / 16.0f);
    for (unsigned i = 0; i < measure->count; ++i) {
        if (append_address(call, measure->rom[i]) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (measure->action == READ_ALL && dgx_tcl_append_float(call, measure->raw[i] / 16.0f) != DGX_TCL_OK) return DGX_TCL_ERROR;
    }
    return DGX_TCL_OK;
}

static void release_job(void *object)
{
    dgx_tcl_ds18b20_free(object);
}

static dgx_tcl_status_t start(dgx_tcl_call_t *call, dgx_tcl_ds18b20_t *self, action_t action, const uint8_t *rom)
{
    if (call->tcl->lights) return dgx_tcl_error(call, DGX_TCL_LIT("1-Wire transactions require a script that can wait"));
    if (self->busy) return extra_error(call, ESP_ERR_INVALID_STATE);
    extra_io_job_t *job = extra_io_job_new(NULL, sizeof(measure_t), 0);
    if (!job) return extra_error(call, ESP_ERR_NO_MEM);
    measure_t *measure = (measure_t *)job->data;
    measure->action = action;
    if (action == READ_ONE) measure->count = 1;
    if (rom) {
        memcpy(measure->rom[0], rom, ROM_SIZE);
        measure->addressed = true;
    }
    job->run = run;
    job->result = give;
    job->release = release_job;
    job->object = self;
    self->busy = true;
    atomic_fetch_add(&self->refs, 1);
    return extra_io_submit(call, self->worker, job);
}

static dgx_tcl_status_t resume(dgx_tcl_call_t *call, dgx_tcl_ds18b20_t *self)
{
    extra_io_job_t *job = (extra_io_job_t *)call->state;
    if (call->entry != DGX_TCL_ENTRY_CANCEL) {
        if (!atomic_load(&job->done)) return extra_io_resume(call);
        measure_t *measure = (measure_t *)job->data;
        /* without the object, destroyed during the pause, there is no line to read */
        if (measure->converting && !self) job->error = ESP_ERR_INVALID_STATE;
        if (measure->converting && job->error == ESP_OK) {
            int64_t left = measure->ready - esp_timer_get_time();
            if (left > 0) return dgx_tcl_wait_ms(call, (int32_t)(left / 1000) + 1);
            atomic_store(&job->done, false);
            atomic_fetch_add(&job->refs, 1);
            atomic_fetch_add(&self->refs, 1);
            extra_io_enqueue(self->worker, &job->work);
            return dgx_tcl_wait_ms(call, 1);
        }
    }
    if (self) self->busy = false;
    return extra_io_resume(call);
}

dgx_tcl_status_t dgx_tcl_ds18b20_ds18b20_search(dgx_tcl_call_t *call, dgx_tcl_ds18b20_t *self)
{
    return call->entry ? resume(call, self) : start(call, self, SEARCH, NULL);
}

dgx_tcl_status_t dgx_tcl_ds18b20_ds18b20_read_all(dgx_tcl_call_t *call, dgx_tcl_ds18b20_t *self)
{
    return call->entry ? resume(call, self) : start(call, self, READ_ALL, NULL);
}

dgx_tcl_status_t dgx_tcl_ds18b20_ds18b20_read(dgx_tcl_call_t *call, dgx_tcl_ds18b20_t *self, dgx_tcl_str_t address)
{
    if (call->entry) return resume(call, self);
    if (!address.len) return start(call, self, READ_ONE, NULL);
    uint8_t rom[ROM_SIZE];
    if (address.len != ROM_SIZE * 2) return extra_error(call, ESP_ERR_INVALID_ARG);
    for (int i = 0; i < ROM_SIZE * 2; ++i) {
        char c = address.text[i];
        int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) return extra_error(call, ESP_ERR_INVALID_ARG);
        rom[i / 2] = (uint8_t)(i % 2 ? rom[i / 2] | digit : digit << 4);
    }
    if (crc8(rom, ROM_SIZE)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!thermometer(rom)) return extra_error(call, ESP_ERR_NOT_SUPPORTED);
    return start(call, self, READ_ONE, rom);
}

dgx_tcl_status_t dgx_tcl_extra_ds18b20_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_ds18b20_commands, NULL);
}
