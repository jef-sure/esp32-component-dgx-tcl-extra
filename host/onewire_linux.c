/*
 * The 1-Wire line on the linux target: DS18B20 sensors with the temperatures the environment variable DGX_DS18B20 gives,
 * "21.5 -10.125", on every pin, or nothing. They answer bit by bit, as the sensors do on a wire.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "onewire.h"
#include "unconnected.h"

#define SENSORS_MAX 64

typedef struct {
    uint8_t rom[8];
    uint8_t scratchpad[9];
    float temperature;
    bool selected;
} sensor_t;

static sensor_t sensors[SENSORS_MAX];
static unsigned sensor_count;
/* what the master is doing since the reset */
static enum {IDLE, ROM_COMMAND, MATCH, SEARCH, FUNCTION, WRITE, READ} state;
static unsigned position;
static uint8_t shift;

static uint8_t crc8(const uint8_t *data, size_t size)
{
    uint8_t crc = 0;
    while (size--) {
        crc ^= *data++;
        for (int i = 0; i < 8; ++i) crc = crc & 1 ? crc >> 1 ^ 0x8c : crc >> 1;
    }
    return crc;
}

static bool bit_of(const uint8_t *data, unsigned i)
{
    return data[i / 8] >> i % 8 & 1;
}

esp_err_t extra_onewire_open(int pin, bool pullup)
{
    sensor_count = 0;
    const char *text = getenv("DGX_DS18B20");
    while (text && sensor_count < SENSORS_MAX) {
        char *end;
        float temperature = strtof(text, &end);
        if (end == text) break;
        text = end;
        sensor_t *sensor = &sensors[sensor_count++];
        /* 85 degrees until the first conversion */
        *sensor = (sensor_t){.temperature = temperature, .scratchpad = {0x50, 0x05, 0x4b, 0x46, 0x7f, 0xff, 0x0c, 0x10}};
        sensor->rom[0] = 0x28;
        uint32_t serial = sensor_count * UINT32_C(2654435761);
        memcpy(sensor->rom + 1, &serial, sizeof serial);
        sensor->rom[7] = crc8(sensor->rom, 7);
        sensor->scratchpad[8] = crc8(sensor->scratchpad, 8);
    }
    if (!sensor_count) UNCONNECTED("the 1-Wire line on GPIO %d has no sensors: DGX_DS18B20 is not set", pin);
    return ESP_OK;
}

void extra_onewire_close(int pin)
{
}

esp_err_t extra_onewire_reset(int pin, bool *present)
{
    for (unsigned i = 0; i < sensor_count; ++i) sensors[i].selected = true;
    state = ROM_COMMAND;
    position = 0;
    *present = sensor_count;
    return ESP_OK;
}

static void convert(sensor_t *sensor)
{
    int unused_bits = 3 - (sensor->scratchpad[4] >> 5 & 3);
    int raw = (int)floorf(sensor->temperature * 16) & ~((1 << unused_bits) - 1);
    sensor->scratchpad[0] = raw & 0xff;
    sensor->scratchpad[1] = raw >> 8 & 0xff;
    sensor->scratchpad[8] = crc8(sensor->scratchpad, 8);
}

static void byte_written(uint8_t byte)
{
    if (state == ROM_COMMAND) {
        state = byte == 0xf0 ? SEARCH : byte == 0x55 ? MATCH : byte == 0xcc ? FUNCTION : IDLE;
    } else if (state == FUNCTION) {
        state = byte == 0x4e ? WRITE : byte == 0xbe ? READ : IDLE;
        for (unsigned i = 0; byte == 0x44 && i < sensor_count; ++i) {
            if (sensors[i].selected) convert(&sensors[i]);
        }
    } else return;
    position = 0;
}

void extra_onewire_write_bit(int pin, bool bit)
{
    if (state == MATCH || state == SEARCH) {
        unsigned at = state == MATCH ? position : position / 3;
        for (unsigned i = 0; i < sensor_count; ++i) sensors[i].selected = sensors[i].selected && bit_of(sensors[i].rom, at) == bit;
        ++position;
        if (at == 63) {
            state = state == MATCH ? FUNCTION : IDLE;
            position = 0;
        }
        return;
    }
    if (state == WRITE) {
        for (unsigned i = 0; i < sensor_count && position < 24; ++i) {
            if (!sensors[i].selected) continue;
            uint8_t *byte = &sensors[i].scratchpad[2 + position / 8];
            *byte = (uint8_t)((*byte & ~(1u << position % 8)) | (unsigned)bit << position % 8);
            sensors[i].scratchpad[8] = crc8(sensors[i].scratchpad, 8);
        }
        ++position;
        return;
    }
    shift = (uint8_t)(shift >> 1 | bit << 7);
    if (++position == 8) byte_written(shift);
}

/* A wire: any sensor that sends 0 pulls it down. */
bool extra_onewire_read_bit(int pin)
{
    bool line = true;
    for (unsigned i = 0; i < sensor_count; ++i) {
        if (!sensors[i].selected) continue;
        if (state == SEARCH) line = line && bit_of(sensors[i].rom, position / 3) != (position % 3 == 1);
        else if (state == READ && position < 72) line = line && bit_of(sensors[i].scratchpad, position);
    }
    ++position;
    return line;
}
