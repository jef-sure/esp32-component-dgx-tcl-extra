/* The camera of the computer: eight color bars and a white strip that moves down, a new picture every 40 ms. A picture is
 * a baseline JPEG of blocks of one color each, so it holds the DC coefficients alone. */
#include <stdlib.h>
#include <string.h>

#include "esp_camera.h"
#include "esp_timer.h"
#include "unconnected.h"

enum { BLOCK = 8, BARS = 8, COMPONENTS = 3, PERIOD_US = 40000, STRIPS = 30 };

const resolution_info_t resolution[] = {
    {96, 96}, {160, 120}, {240, 240}, {320, 240}, {400, 296}, {480, 320}, {640, 480}, {800, 600}, {1024, 768}, {1280, 720},
    {1280, 1024}, {1600, 1200}, {1920, 1080}, {2048, 1536}, {2560, 1440}, {2560, 1920},
};

/* Y, Cb and Cr of white, yellow, cyan, green, magenta, red, blue and black, less 128 */
static const int8_t bars[BARS][COMPONENTS] = {
    {127, 0, 0}, {98, -128, 18}, {51, 43, -128}, {22, -85, -107}, {-23, 84, 106}, {-52, -43, 127}, {-99, 127, -21}, {-128, 0, 0},
};

static sensor_t sensor;
static camera_fb_t frame;
static int64_t next_picture;
static unsigned pictures;
static bool mirrored, flipped;

typedef struct {
    uint8_t *to;
    uint32_t bits;
    unsigned count;
} writer_t;

static void put_bits(writer_t *writer, uint32_t bits, unsigned count)
{
    writer->bits = writer->bits << count | bits;
    writer->count += count;
    while (writer->count >= 8) {
        writer->count -= 8;
        const uint8_t byte = writer->bits >> writer->count;
        *writer->to++ = byte;
        if (byte == 0xff) *writer->to++ = 0;
    }
}

/* The difference of a DC coefficient from that of the last block, and the end of the block. */
static void put_block(writer_t *writer, int difference)
{
    static const struct {
        uint8_t code, length;
    } codes[] = {{0, 2}, {2, 3}, {3, 3}, {4, 3}, {5, 3}, {6, 3}, {14, 4}, {30, 5}, {62, 6}};
    const unsigned size = difference ? 32 - __builtin_clz(abs(difference)) : 0;
    put_bits(writer, codes[size].code, codes[size].length);
    if (size) put_bits(writer, difference < 0 ? difference + (1 << size) - 1 : difference, size);
    put_bits(writer, 0, 1);
}

static uint8_t *put_header(uint8_t *to, unsigned width, unsigned height)
{
    static const uint8_t start[] = {0xff, 0xd8, 0xff, 0xdb, 0, 67, 0};
    const uint8_t size[] = {0xff, 0xc0, 0, 17, 8, height >> 8, height, width >> 8, width, 3, 1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0};
    static const uint8_t tables[] = {
        0xff, 0xc4, 0, 31, 0x00, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11,
        0xff, 0xc4, 0, 20, 0x10, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0xff, 0xda, 0, 12, 3, 1, 0, 2, 0, 3, 0, 0, 63, 0,
    };
    to = (uint8_t *)memcpy(to, start, sizeof start) + sizeof start;
    /* a step of 8 makes the DC coefficient of a block its color */
    to = (uint8_t *)memset(to, 8, 64) + 64;
    to = (uint8_t *)memcpy(to, size, sizeof size) + sizeof size;
    return (uint8_t *)memcpy(to, tables, sizeof tables) + sizeof tables;
}

static void draw_picture(void)
{
    const unsigned width = resolution[sensor.status.framesize].width, height = resolution[sensor.status.framesize].height;
    const unsigned columns = (width + BLOCK - 1) / BLOCK, rows = (height + BLOCK - 1) / BLOCK;
    const unsigned strip = pictures++ % STRIPS * rows / STRIPS;
    writer_t writer = {.to = put_header(frame.buf, width, height)};
    int last[COMPONENTS] = {0};
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned row = flipped ? rows - 1 - i : i;
        for (unsigned j = 0; j < columns; ++j) {
            const unsigned column = mirrored ? columns - 1 - j : j;
            const int8_t *color = bars[row == strip ? 0 : column * BARS / columns];
            for (unsigned k = 0; k < COMPONENTS; ++k) {
                put_block(&writer, color[k] - last[k]);
                last[k] = color[k];
            }
        }
    }
    put_bits(&writer, 0x7f, 7);
    *writer.to++ = 0xff;
    *writer.to++ = 0xd9;
    frame.len = writer.to - frame.buf;
    frame.width = width;
    frame.height = height;
    frame.format = PIXFORMAT_JPEG;
}

static int set_level(sensor_t *object, int level)
{
    return 0;
}

static int set_mirror(sensor_t *object, int enable)
{
    mirrored = enable;
    return 0;
}

static int set_flip(sensor_t *object, int enable)
{
    flipped = enable;
    return 0;
}

esp_err_t esp_camera_init(const camera_config_t *config)
{
    const resolution_info_t *size = &resolution[config->frame_size];
    /* three blocks for 64 pixels, each of 15 bits at most, and a zero after each 0xff */
    frame.buf = malloc((size_t)size->width * size->height / 4 + 1024);
    if (!frame.buf) return ESP_ERR_NO_MEM;
    sensor = (sensor_t){
        .status.framesize = config->frame_size, .set_quality = set_level, .set_brightness = set_level, .set_contrast = set_level,
        .set_saturation = set_level, .set_ae_level = set_level, .set_hmirror = set_mirror, .set_vflip = set_flip,
    };
    mirrored = flipped = false;
    pictures = 0;
    next_picture = esp_timer_get_time() + PERIOD_US;
    UNCONNECTED("no camera is connected: its pictures are color bars");
    return ESP_OK;
}

esp_err_t esp_camera_deinit(void)
{
    free(frame.buf);
    frame.buf = NULL;
    return ESP_OK;
}

bool esp_camera_available_frames(void)
{
    return frame.buf && esp_timer_get_time() >= next_picture;
}

camera_fb_t *esp_camera_fb_get(void)
{
    const int64_t now = esp_timer_get_time();
    draw_picture();
    frame.timestamp = (struct timeval){.tv_sec = now / 1000000, .tv_usec = now % 1000000};
    next_picture = now + PERIOD_US;
    return &frame;
}

void esp_camera_fb_return(camera_fb_t *used)
{
}

sensor_t *esp_camera_sensor_get(void)
{
    return &sensor;
}

camera_sensor_info_t *esp_camera_sensor_get_info(sensor_id_t *id)
{
    static camera_sensor_info_t info = {.name = "color bars"};
    return &info;
}
