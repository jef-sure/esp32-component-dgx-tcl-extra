/* The bytes of an MP3 stream over HTTP: redirections, playlists, and the titles SHOUTcast and Icecast put between the
 * bytes of the sound. A station that breaks off is connected to again. */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "io.h"
#include "mp3_track.h"
#include "utf8_priv.h"
#include "freertos/task.h"

#if CONFIG_IDF_TARGET_LINUX
enum { TASK_STACK = 32768, TASK_PRIORITY = EXTRA_LINUX_TASK_PRIORITY };
#else
enum { TASK_STACK = 6144, TASK_PRIORITY = tskIDLE_PRIORITY + 4 };
#endif
/* SILENT_MS: a connection that gives nothing for so long has broken. HOPS: redirections and playlists on the way. */
enum { READ_MS = 200, SILENT_MS = 10000, HOPS = 6, PLAYLIST_BYTES = 2048, TITLE_BYTES = 16 * 255 };

static const char TAG[] = "tcl_mp3";

typedef struct {
    extra_mp3_track_t *track;
    esp_http_client_handle_t http;
    char type[48];             /* Content-Type */
    size_t interval;           /* bytes of sound between two titles, 0 for none */
    bool station;              /* a stream without an end */
    uint8_t bytes[1024];
} receiver_t;

void extra_mp3_utf8(char to[EXTRA_MP3_TEXT], const char *text, size_t size)
{
    size_t n = 0;
    if (extra_valid_utf8((const uint8_t *)text, size)) {
        n = size < EXTRA_MP3_TEXT ? size : EXTRA_MP3_TEXT - 1;
        while (n < size && n && ((uint8_t)text[n] & 0xc0) == 0x80) --n;
        memcpy(to, text, n);
    } else {
        for (size_t i = 0; i < size && n < EXTRA_MP3_TEXT - 2; ++i) {
            const uint8_t c = text[i];
            if (c < 0x80) {
                to[n++] = c;
            } else {
                to[n++] = 0xc0 | c >> 6;
                to[n++] = 0x80 | (c & 0x3f);
            }
        }
    }
    memset(to + n, 0, EXTRA_MP3_TEXT - n);
}

esp_err_t extra_mp3_network(void)
{
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) err = esp_event_loop_create_default();
    return err == ESP_ERR_INVALID_STATE ? ESP_OK : err;
}

static bool cancelled(const receiver_t *self)
{
    return atomic_load(&self->track->cancelled);
}

static esp_err_t on_header(esp_http_client_event_t *event)
{
    receiver_t *self = event->user_data;
    if (event->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
    const char *key = event->header_key, *value = event->header_value;
    if (!strcasecmp(key, "Content-Type")) {
        strlcpy(self->type, value, sizeof self->type);
    } else if (!strcasecmp(key, "icy-metaint")) {
        self->interval = strtoul(value, NULL, 10);
    } else if (!strcasecmp(key, "icy-name")) {
        extra_mp3_station(self->track, value, strlen(value));
    }
    if (!strncasecmp(key, "icy-", 4)) self->station = true;
    return ESP_OK;
}

/* Some bytes, at most size: 0 at the end of the answer. */
static esp_err_t some(receiver_t *self, void *bytes, size_t size, size_t *count)
{
    const int64_t since = esp_timer_get_time();
    *count = 0;
    for (;;) {
        if (cancelled(self)) return ESP_ERR_INVALID_STATE;
        const int n = esp_http_client_read(self->http, bytes, size);
        if (n >= 0) {
            *count = n;
            return n || esp_http_client_is_complete_data_received(self->http) ? ESP_OK : ESP_ERR_INVALID_SIZE;
        }
        if (n != -ESP_ERR_HTTP_EAGAIN) return ESP_FAIL;
        if (esp_timer_get_time() - since > SILENT_MS * 1000) return ESP_ERR_TIMEOUT;
    }
}

/* So many bytes, fewer only at the end of the answer. */
static esp_err_t as_many(receiver_t *self, void *bytes, size_t size, size_t *count)
{
    size_t got = 0, n = 1;
    esp_err_t err = ESP_OK;
    while (err == ESP_OK && got < size && n) {
        err = some(self, (uint8_t *)bytes + got, size - got, &n);
        got += n;
    }
    *count = got;
    return err;
}

/* StreamTitle='...'; between two stretches of sound. A title may have a quotation mark of its own. */
static void title(receiver_t *self, const char *text)
{
    static const char key[] = "StreamTitle='";
    const char *from = strstr(text, key);
    if (!from) return;
    from += sizeof key - 1;
    const char *to = strstr(from, "';");
    if (!to) to = from + strlen(from);
    extra_mp3_title(self->track, from, to - from);
}

static esp_err_t read_title(receiver_t *self, bool *end)
{
    uint8_t length = 0;
    size_t count;
    esp_err_t err = as_many(self, &length, 1, &count);
    *end = !count;
    if (err != ESP_OK || !length) return err;
    const size_t size = length * 16;
    char *text = malloc(size + 1);
    if (!text) return ESP_ERR_NO_MEM;
    err = as_many(self, text, size, &count);
    text[count] = 0;
    if (err == ESP_OK && count == size) title(self, text);
    *end = count < size;
    free(text);
    return err;
}

static esp_err_t receive_sound(receiver_t *self)
{
    extra_mp3_track_t *track = self->track;
    size_t until = self->interval;
    for (;;) {
        size_t size = sizeof self->bytes, count;
        if (self->interval && size > until) size = until;
        esp_err_t err = some(self, self->bytes, size, &count);
        if (err != ESP_OK) return err;
        if (!count) return ESP_OK;
        for (size_t at = 0; at < count;) {
            if (cancelled(self)) return ESP_ERR_INVALID_STATE;
            at += xStreamBufferSend(track->stream, self->bytes + at, count - at, pdMS_TO_TICKS(50));
        }
        track->sent += count;
        if (self->interval && !(until -= count)) {
            bool end;
            err = read_title(self, &end);
            if (err != ESP_OK || end) return err;
            until = self->interval;
        }
    }
}

/* The first address of a playlist, .m3u or .pls, in place of the address of the playlist. */
static esp_err_t read_playlist(receiver_t *self)
{
    char *text = malloc(PLAYLIST_BYTES + 1);
    if (!text) return ESP_ERR_NO_MEM;
    size_t count;
    esp_err_t err = as_many(self, text, PLAYLIST_BYTES, &count);
    text[count] = 0;
    if (err == ESP_OK) {
        /* #EXT-X- marks HLS, whose addresses are those of pieces a few seconds long */
        char *address = strstr(text, "#EXT-X-") ? NULL : strstr(text, "http://");
        char *secure = strstr(text, "#EXT-X-") ? NULL : strstr(text, "https://");
        if (!address || (secure && secure < address)) address = secure;
        if (address) {
            address[strcspn(address, "\r\n\t ")] = 0;
            err = esp_http_client_set_url(self->http, address);
        } else {
            err = ESP_ERR_NOT_SUPPORTED;
        }
    }
    free(text);
    return err;
}

static bool has(const char *type, const char *word)
{
    return strcasestr(type, word) != NULL;
}

/* Of the other kinds of sound a type names some, and a page is none; the rest is left to the decoder. */
static bool other_kind(const char *type)
{
    if (has(type, "mpeg") || has(type, "mp3") || has(type, "mpg")) return has(type, "mpegurl");
    return !strncasecmp(type, "audio/", 6) || !strncasecmp(type, "text/", 5) || has(type, "ogg");
}

static esp_err_t receive(receiver_t *self)
{
    extra_mp3_track_t *track = self->track;
    for (unsigned hop = 0; hop < HOPS; ++hop) {
        if (cancelled(self)) return ESP_ERR_INVALID_STATE;
        self->type[0] = 0;
        self->interval = 0;
        self->station = false;
        esp_http_client_set_timeout_ms(self->http, track->connect_ms);
        esp_err_t err = esp_http_client_open(self->http, 0);
        if (err != ESP_OK) return err;
        const int64_t length = esp_http_client_fetch_headers(self->http);
        if (length < 0) return length == -ESP_ERR_HTTP_EAGAIN ? ESP_ERR_TIMEOUT : ESP_ERR_HTTP_FETCH_HEADER;
        esp_http_client_set_timeout_ms(self->http, READ_MS);
        const int status = esp_http_client_get_status_code(self->http);
        if (status >= 301 && status <= 308 && status != 304) {
            err = esp_http_client_set_redirection(self->http);
        } else if (status != 200) {
            track->status = status;
            return ESP_ERR_INVALID_RESPONSE;
        } else if (!self->interval && (has(self->type, "mpegurl") || has(self->type, "scpls"))) {
            err = read_playlist(self);
        } else if (other_kind(self->type)) {
            ESP_LOGW(TAG, "not MP3: %s", self->type);
            return ESP_ERR_NOT_SUPPORTED;
        } else {
            return receive_sound(self);
        }
        esp_http_client_close(self->http);
        if (err != ESP_OK) return err;
    }
    return ESP_ERR_INVALID_RESPONSE;
}

static esp_err_t connect_and_receive(receiver_t *self)
{
    const extra_mp3_track_t *track = self->track;
    esp_http_client_config_t config = {
        .url = track->url,
        .timeout_ms = track->connect_ms,
        .disable_auto_redirect = true,
        .cert_pem = track->ca,
        .event_handler = on_header,
        .user_data = self,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,
    };
#ifdef CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    if (!track->ca) config.crt_bundle_attach = esp_crt_bundle_attach;
#endif
    self->http = esp_http_client_init(&config);
    if (!self->http) return ESP_FAIL;
    esp_err_t err = esp_http_client_set_header(self->http, "Icy-MetaData", "1");
    if (err == ESP_OK) err = receive(self);
    esp_http_client_cleanup(self->http);
    return err;
}

static void receiver_task(void *arg)
{
    extra_mp3_track_t *track = arg;
    receiver_t *self = calloc(1, sizeof *self);
    esp_err_t err = ESP_ERR_NO_MEM;
    if (self) {
        self->track = track;
        bool station = false;
        for (unsigned failures = 0;;) {
            const size_t before = track->sent;
            track->status = 0;
            err = connect_and_receive(self);
            station = station || (self->station && track->sent);
            if (cancelled(self) || !station) break;
            /* a station has no end: whatever the reason, it is connected to again, after 1 s, 2 s and then every 4 s */
            failures = track->sent == before ? failures + 1 : 0;
            const unsigned seconds = failures > 1 ? 4 : failures + 1;
            ESP_LOGW(TAG, "the station broke off: %s, again in %u s",
                err == ESP_OK ? "closed by the server" : esp_err_to_name(err), seconds);
            for (unsigned i = 0; i < seconds * 20 && !cancelled(self); ++i) vTaskDelay(pdMS_TO_TICKS(50));
            if (cancelled(self)) break;
        }
        free(self);
    }
    track->network_error = err;
    atomic_store(&track->received, true);
    xSemaphoreGive(track->receiver_done);
    extra_mp3_track_release(track);
    vTaskDelete(NULL);
}

esp_err_t extra_mp3_receive(extra_mp3_track_t *track)
{
    track->receiver_done = xSemaphoreCreateBinaryStatic(&track->receiver_done_buffer);
    atomic_fetch_add(&track->refs, 1);
    if (xTaskCreate(receiver_task, "tcl_mp3_http", TASK_STACK, track, TASK_PRIORITY, NULL) == pdPASS) return ESP_OK;
    extra_mp3_track_release(track);
    track->receiver_done = NULL;
    return ESP_ERR_NO_MEM;
}

void extra_mp3_receive_end(extra_mp3_track_t *track)
{
    if (track->receiver_done) xSemaphoreTake(track->receiver_done, portMAX_DELAY);
}
