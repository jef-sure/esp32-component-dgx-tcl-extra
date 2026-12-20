#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "extra_clock_tcl.h"

static pthread_mutex_t clock_lock = PTHREAD_MUTEX_INITIALIZER;

dgx_tcl_status_t dgx_tcl_clock_seconds(dgx_tcl_call_t *call)
{
    time_t now = time(NULL);
    if (now < INT32_MIN || now > INT32_MAX) return extra_error(call, ESP_ERR_INVALID_SIZE);
    return dgx_tcl_return_int(call, (int32_t)now);
}

dgx_tcl_status_t dgx_tcl_clock_timezone(dgx_tcl_call_t *call, dgx_tcl_str_t zone)
{
    if (memchr(zone.text, '\0', zone.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&clock_lock);
    int result = setenv("TZ", zone.text, 1);
    if (result == 0) tzset();
    pthread_mutex_unlock(&clock_lock);
    return result == 0 ? DGX_TCL_OK : extra_error(call, ESP_ERR_NO_MEM);
}

dgx_tcl_status_t dgx_tcl_clock_format(dgx_tcl_call_t *call, int32_t seconds, dgx_tcl_str_t format, bool gmt)
{
    if (memchr(format.text, '\0', format.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (format.len > SIZE_MAX / 128 - 1) return extra_error(call, ESP_ERR_INVALID_SIZE);
    /* A literal prefix distinguishes empty formatted text from a full buffer. */
    char *pattern = malloc(format.len + 2);
    if (!pattern) return extra_error(call, ESP_ERR_NO_MEM);
    pattern[0] = ' ';
    memcpy(pattern + 1, format.text, format.len + 1);
    time_t time = seconds;
    struct tm tm;
    pthread_mutex_lock(&clock_lock);
    struct tm *converted = gmt ? gmtime_r(&time, &tm) : localtime_r(&time, &tm);
    char *text = NULL;
    size_t size = 128;
    size_t max_size = (format.len + 1) * 128;
    size_t length = 0;
    bool exhausted = false;
    if (converted) {
        for (;;) {
            char *next = realloc(text, size);
            if (!next) break;
            text = next;
            length = strftime(text, size, pattern, &tm);
            if (length) break;
            if (size == max_size) {
                exhausted = true;
                break;
            }
            size = size > max_size / 2 ? max_size : size * 2;
        }
    }
    pthread_mutex_unlock(&clock_lock);
    free(pattern);
    dgx_tcl_status_t status;
    if (!converted) status = extra_error(call, ESP_ERR_INVALID_ARG);
    else if (!length) status = extra_error(call, exhausted ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM);
    else status = dgx_tcl_return_str(call, text + 1, length - 1);
    free(text);
    return status;
}

dgx_tcl_status_t dgx_tcl_extra_clock_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_clock_commands, NULL);
}
