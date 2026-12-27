#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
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

/* The fields a pattern has read; those not read stay ABSENT. */
#define ABSENT INT32_MIN

typedef struct {
    int32_t year, month, day, hour, hour12, minute, second, pm, seconds, offset;
} scanned_t;

typedef struct {
    const char *at, *end;
} reader_t;

static const char month_names[][10] = {"January", "February", "March",     "April",   "May",      "June",
                                       "July",    "August",   "September", "October", "November", "December"};
static const char day_names[][10]   = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static bool is_space(char c)
{
    return c == ' ' || (c >= '\t' && c <= '\r');
}

static void skip_spaces(reader_t *in)
{
    while (in->at < in->end && is_space(*in->at)) ++in->at;
}

/* One to `digits` decimal digits, after any spaces, with a value from low to high. */
static bool read_number(reader_t *in, int digits, int32_t low, int32_t high, int32_t *value)
{
    skip_spaces(in);
    const char *start = in->at;
    int64_t     n     = 0;
    while (in->at < in->end && in->at - start < digits && *in->at >= '0' && *in->at <= '9') n = n * 10 + (*in->at++ - '0');
    if (in->at == start || n < low || n > high) return false;
    *value = (int32_t)n;
    return true;
}

/* A name whole or by its first three letters, in any case. */
static bool read_name(reader_t *in, const char (*names)[10], int count, int32_t *index)
{
    skip_spaces(in);
    size_t left = in->end - in->at;
    for (int i = 0; i < count; ++i) {
        size_t len = strlen(names[i]);
        if (left < len || strncasecmp(in->at, names[i], len) != 0) len = 3;
        if (left < len || strncasecmp(in->at, names[i], len) != 0) continue;
        in->at += len;
        *index = i;
        return true;
    }
    return false;
}

/* Z, +hh, +hhmm or +hh:mm, as seconds east of UTC. */
static bool read_offset(reader_t *in, int32_t *offset)
{
    skip_spaces(in);
    if (in->at == in->end) return false;
    char sign = *in->at++;
    if (sign == 'Z' || sign == 'z') {
        *offset = 0;
        return true;
    }
    if (sign != '+' && sign != '-') return false;
    int32_t part[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        const char *at = in->at;
        if (i && at < in->end && *at == ':') ++at;
        if (i && at == in->at && (at == in->end || *at < '0' || *at > '9')) break;
        if (in->end - at < 2 || at[0] < '0' || at[0] > '9' || at[1] < '0' || at[1] > '9') return false;
        part[i] = (at[0] - '0') * 10 + (at[1] - '0');
        in->at  = at + 2;
    }
    if (part[0] > 23 || part[1] > 59) return false;
    *offset = (part[0] * 60 + part[1]) * 60;
    if (sign == '-') *offset = -*offset;
    return true;
}

static esp_err_t scan_fields(reader_t *in, const char *pattern, size_t len, scanned_t *f)
{
    for (const char *end = pattern + len; pattern < end; ++pattern) {
        if (is_space(*pattern)) {
            skip_spaces(in);
            continue;
        }
        if (*pattern != '%') {
            if (in->at == in->end || *in->at++ != *pattern) return ESP_ERR_INVALID_ARG;
            continue;
        }
        if (++pattern == end) return ESP_ERR_NOT_SUPPORTED;
        bool        read     = true;
        const char *together = NULL;
        int32_t     day;
        switch (*pattern) {
        case 'Y': read = read_number(in, 4, 0, 9999, &f->year); break;
        case 'y':
            read = read_number(in, 2, 0, 99, &f->year);
            if (read) f->year += f->year < 69 ? 2000 : 1900;
            break;
        case 'm': read = read_number(in, 2, 1, 12, &f->month); break;
        case 'b':
        case 'B':
        case 'h':
            read = read_name(in, month_names, 12, &f->month);
            if (read) ++f->month;
            break;
        case 'd':
        case 'e': read = read_number(in, 2, 1, 31, &f->day); break;
        case 'a':
        case 'A': read = read_name(in, day_names, 7, &day); break;
        case 'H':
            read      = read_number(in, 2, 0, 23, &f->hour);
            f->hour12 = ABSENT;
            break;
        case 'I':
            read    = read_number(in, 2, 1, 12, &f->hour12);
            f->hour = ABSENT;
            break;
        case 'p': {
            skip_spaces(in);
            read = false;
            for (int i = 0; i < 2 && !read; ++i) {
                if (in->end - in->at < 2 || strncasecmp(in->at, i ? "PM" : "AM", 2) != 0) continue;
                in->at += 2;
                f->pm = i;
                read  = true;
            }
            break;
        }
        case 'M': read = read_number(in, 2, 0, 59, &f->minute); break;
        case 'S': read = read_number(in, 2, 0, 60, &f->second); break; /* 60 is a leap second */
        case 's': {
            skip_spaces(in);
            bool minus = in->at < in->end && *in->at == '-';
            if (minus) ++in->at;
            if (in->at == in->end || *in->at < '0' || *in->at > '9') return ESP_ERR_INVALID_ARG;
            int64_t n = 0;
            while (in->at < in->end && *in->at >= '0' && *in->at <= '9') {
                n = n * 10 + (*in->at++ - '0');
                if (n > INT32_MAX) return ESP_ERR_INVALID_SIZE;
            }
            f->seconds = (int32_t)(minus ? -n : n);
            break;
        }
        case 'z': read = read_offset(in, &f->offset); break;
        case 'F': together = "%Y-%m-%d"; break;
        case 'T': together = "%H:%M:%S"; break;
        case 'R': together = "%H:%M"; break;
        case '%': read = in->at < in->end && *in->at++ == '%'; break;
        default: return ESP_ERR_NOT_SUPPORTED;
        }
        if (together) {
            esp_err_t err = scan_fields(in, together, strlen(together), f);
            if (err != ESP_OK) return err;
        }
        if (!read) return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

static bool fits(int64_t seconds)
{
    return seconds >= INT32_MIN && seconds <= INT32_MAX;
}

static bool leap(int32_t year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int32_t days_in_month(int32_t year, int32_t month)
{
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[month - 1] + (month == 2 && leap(year));
}

/* Seconds of a date and time of the Gregorian calendar as if it was UTC: ESP-IDF has no timegm(). */
static int64_t civil_seconds(int32_t year, int32_t month, int32_t day, int32_t hour, int32_t minute, int32_t second)
{
    static const int16_t before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    int32_t y    = year + 399; /* full years before this one, moved by 400 to stay positive in year 0 */
    int64_t days = (int64_t)y * 365 + y / 4 - y / 100 + y / 400 + before[month - 1] + day - 1;
    if (month > 2 && leap(year)) ++days;
    days -= 146097 + 719162; /* the 400 years, and the days from year 1 to 1970 */
    return ((days * 24 + hour) * 60 + minute) * 60 + second;
}

/* How far the local time is ahead of UTC at that moment. */
static bool local_offset(int64_t at, int64_t *offset)
{
    time_t    time = (time_t)at;
    struct tm tm;
    if (!localtime_r(&time, &tm)) return false;
    *offset = civil_seconds(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec) - at;
    return true;
}

/*
 * The moment the local clock shows `civil`. When the clock is moved back, an hour comes twice, and the first one is
 * taken; when it is moved forward, the time it skips is counted on from before the change, 02:30 becomes 03:30.
 */
static bool from_local(int64_t civil, int64_t *at)
{
    int64_t before, after, there;
    if (!local_offset(civil - 86400, &before) || !local_offset(civil + 86400, &after)) return false;
    *at = civil - before;
    if (before == after) return true;
    if (!local_offset(*at, &there)) return false;
    if (there == before) return true;
    if (!local_offset(civil - after, &there)) return false;
    if (there == after) *at = civil - after;
    return true;
}

static esp_err_t resolve(scanned_t *f, bool gmt, int64_t *result)
{
    if (f->seconds != ABSENT) {
        *result = f->seconds;
        return ESP_OK;
    }
    bool local = !gmt && f->offset == ABSENT;
    if (f->offset == ABSENT) f->offset = 0;
    if (f->year == ABSENT) {
        /* what is larger than the fields read is that of today */
        time_t    now = time(NULL) + f->offset;
        struct tm tm;
        if (!(local ? localtime_r(&now, &tm) : gmtime_r(&now, &tm))) return ESP_ERR_INVALID_ARG;
        f->year = tm.tm_year + 1900;
        if (f->month == ABSENT) {
            f->month = tm.tm_mon + 1;
            if (f->day == ABSENT) f->day = tm.tm_mday;
        }
    }
    if (f->month == ABSENT) f->month = 1;
    if (f->day == ABSENT) f->day = 1;
    if (f->day > days_in_month(f->year, f->month)) return ESP_ERR_INVALID_ARG;
    if (f->hour12 != ABSENT) f->hour = f->hour12 % 12 + (f->pm == 1 ? 12 : 0);
    if (f->hour == ABSENT) f->hour = 0;
    if (f->minute == ABSENT) f->minute = 0;
    if (f->second == ABSENT) f->second = 0;
    int64_t civil = civil_seconds(f->year, f->month, f->day, f->hour, f->minute, f->second);
    if (local) return from_local(civil, result) ? ESP_OK : ESP_ERR_INVALID_ARG;
    *result = civil - f->offset;
    return ESP_OK;
}

dgx_tcl_status_t dgx_tcl_clock_scan(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_str_t format, bool gmt)
{
    scanned_t f  = {ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT};
    reader_t  in = {text.text, text.text + text.len};
    esp_err_t err = scan_fields(&in, format.text, format.len, &f);
    if (err == ESP_OK && in.at != in.end) err = ESP_ERR_INVALID_ARG;
    int64_t seconds = 0;
    if (err == ESP_OK) {
        pthread_mutex_lock(&clock_lock);
        err = resolve(&f, gmt, &seconds);
        pthread_mutex_unlock(&clock_lock);
    }
    if (err == ESP_OK && !fits(seconds)) err = ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK) return extra_error(call, err);
    return dgx_tcl_return_int(call, (int32_t)seconds);
}

/* Moves the date by days or by months; the time of day stays, and a day the month does not have becomes its last. */
static esp_err_t move_date(int64_t *at, int64_t days, int64_t months, bool gmt)
{
    int64_t offset = 0;
    if (!gmt && !local_offset(*at, &offset)) return ESP_ERR_INVALID_ARG;
    int64_t civil = *at + offset + days * 86400;
    if (months) {
        time_t    time = (time_t)civil;
        struct tm tm;
        if (!gmtime_r(&time, &tm)) return ESP_ERR_INVALID_ARG;
        int64_t month = (tm.tm_year + 1900) * 12LL + tm.tm_mon + months;
        if (month < 1900 * 12 || month > 2040 * 12) return ESP_ERR_INVALID_SIZE; /* 32-bit seconds end before */
        int32_t year = (int32_t)(month / 12), in_year = (int32_t)(month % 12) + 1;
        int32_t last = days_in_month(year, in_year);
        civil = civil_seconds(year, in_year, tm.tm_mday < last ? tm.tm_mday : last, tm.tm_hour, tm.tm_min, tm.tm_sec);
    }
    if (civil < INT32_MIN - 86400LL || civil > INT32_MAX + 86400LL) return ESP_ERR_INVALID_SIZE;
    if (gmt) *at = civil;
    else if (!from_local(civil, at)) return ESP_ERR_INVALID_ARG;
    return ESP_OK;
}

static esp_err_t add_term(int64_t *at, int32_t count, dgx_tcl_str_t unit, bool gmt)
{
    static const struct {
        char    name[8];
        int32_t seconds, days, months;
    } units[] = {{"second", 1, 0, 0}, {"minute", 60, 0, 0}, {"hour", 3600, 0, 0}, {"day", 0, 1, 0},
                 {"week", 0, 7, 0},   {"month", 0, 0, 1},   {"year", 0, 0, 12}};
    size_t len = unit.len;
    if (len && unit.text[len - 1] == 's') --len;
    for (size_t i = 0; i < sizeof(units) / sizeof(units[0]); ++i) {
        if (len != strlen(units[i].name) || memcmp(unit.text, units[i].name, len) != 0) continue;
        if (count == 0) return ESP_OK; /* also in the second of two equal hours */
        esp_err_t err = ESP_OK;
        if (units[i].seconds) *at += (int64_t)count * units[i].seconds;
        else err = move_date(at, (int64_t)count * units[i].days, (int64_t)count * units[i].months, gmt);
        return err == ESP_OK && !fits(*at) ? ESP_ERR_INVALID_SIZE : err;
    }
    return ESP_ERR_INVALID_ARG;
}

dgx_tcl_status_t dgx_tcl_clock_add(dgx_tcl_call_t *call, int32_t seconds, dgx_tcl_list_t terms, bool gmt)
{
    size_t  count = dgx_tcl_list_count(terms);
    int64_t at    = seconds;
    if (count % 2) return extra_error(call, ESP_ERR_INVALID_ARG);
    for (size_t i = 0; i < count; i += 2) {
        int32_t          number;
        dgx_tcl_str_t    unit;
        dgx_tcl_status_t status = dgx_tcl_list_int(call, terms, i, &number);
        if (status == DGX_TCL_OK) status = dgx_tcl_value_str(call, dgx_tcl_list_item(terms, i + 1), &unit);
        if (status != DGX_TCL_OK) return status;
        pthread_mutex_lock(&clock_lock);
        esp_err_t err = add_term(&at, number, unit, gmt);
        pthread_mutex_unlock(&clock_lock);
        if (err != ESP_OK) return extra_error(call, err);
    }
    return dgx_tcl_return_int(call, (int32_t)at);
}

dgx_tcl_status_t dgx_tcl_extra_clock_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_clock_commands, NULL);
}
