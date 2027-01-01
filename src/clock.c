#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

#include "esp_log.h"
#include "extra_clock_tcl.h"

static pthread_mutex_t clock_lock = PTHREAD_MUTEX_INITIALIZER;

/* The years a pattern reads, 0000 to 9999: the times all these commands take and give. */
#define YEAR_MAX    9999
#define SECONDS_MIN (-62167219200LL) /* 0000-01-01 00:00:00 UTC */
#define SECONDS_MAX 253402300799LL   /* 9999-12-31 23:59:59 UTC */

static bool fits(int64_t seconds)
{
    return seconds >= SECONDS_MIN && seconds <= SECONDS_MAX;
}

dgx_tcl_status_t dgx_tcl_clock_seconds(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_int64(call, time(NULL));
}

static int64_t microseconds(void)
{
    struct timeval now;
    gettimeofday(&now, NULL);
    return (int64_t)now.tv_sec * 1000000 + now.tv_usec;
}

dgx_tcl_status_t dgx_tcl_clock_milliseconds(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_int64(call, microseconds() / 1000);
}

dgx_tcl_status_t dgx_tcl_clock_microseconds(dgx_tcl_call_t *call)
{
    return dgx_tcl_return_int64(call, microseconds());
}

/* struct tm of C as a structure of the script: the names of its members without tm_, their values as they are. */
#define TM_FIELD(name) {#name, offsetof(struct tm, tm_##name), sizeof(int32_t), DGX_TCL_FIELD_INT32}
_Static_assert(sizeof(((struct tm *)0)->tm_sec) == sizeof(int32_t), "the members of struct tm have 32 bits");
static const dgx_tcl_field_t tm_fields[] = {
    TM_FIELD(sec), TM_FIELD(min),  TM_FIELD(hour), TM_FIELD(mday),  TM_FIELD(mon),
    TM_FIELD(year), TM_FIELD(wday), TM_FIELD(yday), TM_FIELD(isdst),
};
static const dgx_tcl_struct_t tm_desc = {"tm", tm_fields, sizeof(tm_fields) / sizeof(tm_fields[0])};

dgx_tcl_status_t dgx_tcl_clock_timezone(dgx_tcl_call_t *call, dgx_tcl_str_t zone)
{
    if (memchr(zone.text, '\0', zone.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    pthread_mutex_lock(&clock_lock);
    int result = setenv("TZ", zone.text, 1);
    if (result == 0) tzset();
    pthread_mutex_unlock(&clock_lock);
    return result == 0 ? DGX_TCL_OK : extra_error(call, ESP_ERR_NO_MEM);
}

typedef struct {
    const char *at, *end;
} reader_t;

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

/*
 * The zone a command counts in: that of the program, which the C library converts, or the one of a string of POSIX,
 * as CET-1CEST,M3.5.0,M10.5.0/3, which is counted here. TZ is never changed for a moment: another task may convert
 * a time meanwhile.
 */
typedef struct {
    char    kind; /* M: a day of the week in a month, J: a day of the year without 29 February, 0: with it */
    int32_t month, week, day;
    int32_t time; /* seconds from the start of that day, by the clock before the change */
} change_t;

typedef struct {
    bool        system;    /* the zone of the program, nothing else is set */
    bool        has_dst;
    const char *name[2];   /* winter time and summer time */
    size_t      len[2];
    int32_t     offset[2]; /* seconds east of UTC */
    change_t    change[2]; /* the start of summer time and its end */
} zone_t;

/* A number of up to `digits` digits with nothing before it, from low to high. */
static bool zone_number(reader_t *in, int digits, int32_t low, int32_t high, int32_t *value)
{
    const char *start = in->at;
    int32_t     n     = 0;
    while (in->at < in->end && in->at - start < digits && *in->at >= '0' && *in->at <= '9') n = n * 10 + (*in->at++ - '0');
    if (in->at == start || n < low || n > high) return false;
    *value = n;
    return true;
}

static bool zone_char(reader_t *in, char c)
{
    if (in->at == in->end || *in->at != c) return false;
    ++in->at;
    return true;
}

/* hh, hh:mm or hh:mm:ss with a sign or without, in seconds */
static bool zone_time(reader_t *in, int32_t hours, int32_t *seconds)
{
    int32_t h, m = 0, s = 0;
    bool    minus = zone_char(in, '-');
    if (!minus) zone_char(in, '+');
    if (!zone_number(in, 3, 0, hours, &h)) return false;
    if (zone_char(in, ':')) {
        if (!zone_number(in, 2, 0, 59, &m)) return false;
        if (zone_char(in, ':') && !zone_number(in, 2, 0, 59, &s)) return false;
    }
    *seconds = (h * 60 + m) * 60 + s;
    if (minus) *seconds = -*seconds;
    return true;
}

static bool is_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/* CET, or <+03>, where digits and signs may stand too */
static bool zone_name(reader_t *in, const char **name, size_t *len)
{
    bool quoted = zone_char(in, '<');
    *name       = in->at;
    while (in->at < in->end && (is_letter(*in->at) || (quoted && ((*in->at >= '0' && *in->at <= '9') || *in->at == '+' || *in->at == '-')))) ++in->at;
    *len = in->at - *name;
    return *len >= 3 && *len <= 31 && (!quoted || zone_char(in, '>'));
}

static bool zone_change(reader_t *in, change_t *c)
{
    c->time = 2 * 3600;
    if (zone_char(in, 'M')) {
        c->kind = 'M';
        if (!zone_number(in, 2, 1, 12, &c->month) || !zone_char(in, '.') || !zone_number(in, 1, 1, 5, &c->week) || !zone_char(in, '.') ||
            !zone_number(in, 1, 0, 6, &c->day))
            return false;
    } else if (zone_char(in, 'J')) {
        c->kind = 'J';
        if (!zone_number(in, 3, 1, 365, &c->day)) return false;
    } else {
        c->kind = 0;
        if (!zone_number(in, 3, 0, 365, &c->day)) return false;
    }
    return !zone_char(in, '/') || zone_time(in, 167, &c->time);
}

static bool zone_parse(reader_t *in, zone_t *zone)
{
    int32_t west;
    if (!zone_name(in, &zone->name[0], &zone->len[0])) return false;
    if (in->at == in->end) return zone->len[0] == 3 && (!memcmp(zone->name[0], "UTC", 3) || !memcmp(zone->name[0], "GMT", 3));
    if (!zone_time(in, 24, &west)) return false;
    zone->offset[0] = -west;
    if (in->at == in->end) return true;
    zone->has_dst   = true;
    zone->offset[1] = zone->offset[0] + 3600;
    if (!zone_name(in, &zone->name[1], &zone->len[1])) return false;
    if (in->at < in->end && *in->at != ',') {
        if (!zone_time(in, 24, &west)) return false;
        zone->offset[1] = -west;
    }
    if (in->at == in->end) { /* without the days of the change they are those of the USA, as in the C library */
        zone->change[0] = (change_t){'M', 3, 2, 0, 2 * 3600};
        zone->change[1] = (change_t){'M', 11, 1, 0, 2 * 3600};
        return true;
    }
    return zone_char(in, ',') && zone_change(in, &zone->change[0]) && zone_char(in, ',') && zone_change(in, &zone->change[1]) &&
           in->at == in->end;
}

/* The zone of the option -timezone, or of -gmt, which is deprecated; its names lie in `text`. */
static esp_err_t zone_of(dgx_tcl_str_t text, bool gmt, zone_t *zone)
{
    static bool warned;
    if (gmt && !warned) {
        warned = true;
        ESP_LOGW("tcl_clock", "-gmt is deprecated and will be removed in version 1.0: use -timezone GMT");
    }
    *zone = (zone_t){.system = !gmt && !text.len, .name = {"GMT", ""}, .len = {3, 0}};
    if (!text.len) return ESP_OK;
    if (gmt) return ESP_ERR_INVALID_ARG;
    reader_t in = {text.text, text.text + text.len};
    if (*in.at == ':') ++in.at; /* :UTC, as Tcl writes it */
    return zone_parse(&in, zone) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

/* The moment of a change in a year, by the clock before it as if that was UTC. */
static int64_t change_civil(const change_t *c, int32_t year)
{
    if (c->kind == 'M') {
        int64_t first = civil_seconds(year, c->month, 1, 0, 0, 0);
        int32_t wday  = (int32_t)(((first / 86400 + 4) % 7 + 7) % 7); /* 1970-01-01 was a Thursday */
        int32_t day   = (c->day - wday + 7) % 7 + (c->week - 1) * 7;
        while (day >= days_in_month(year, c->month)) day -= 7;
        return first + day * 86400LL + c->time;
    }
    int32_t yday = c->kind == 'J' ? c->day - 1 + (leap(year) && c->day >= 60) : c->day;
    return civil_seconds(year, 1, 1, 0, 0, 0) + yday * 86400LL + c->time;
}

/* 1 in summer time of a zone that is not that of the program, 0 in winter time */
static int zone_dst(const zone_t *zone, int64_t at)
{
    if (!zone->has_dst) return 0;
    time_t    time = (time_t)(at + zone->offset[0]);
    struct tm tm;
    if (!gmtime_r(&time, &tm)) return 0;
    int64_t start = change_civil(&zone->change[0], tm.tm_year + 1900) - zone->offset[0];
    int64_t end   = change_civil(&zone->change[1], tm.tm_year + 1900) - zone->offset[1];
    return start < end ? at >= start && at < end : at >= start || at < end;
}

/* The date and time on the clock of a zone. */
static bool zone_tm(const zone_t *zone, int64_t at, struct tm *tm)
{
    time_t time = (time_t)at;
    if (zone->system) return localtime_r(&time, tm) != NULL;
    int dst = zone_dst(zone, at);
    time += zone->offset[dst];
    if (!gmtime_r(&time, tm)) return false;
    tm->tm_isdst = dst;
    return true;
}

dgx_tcl_status_t dgx_tcl_clock_tm(dgx_tcl_call_t *call, int64_t seconds, bool gmt, dgx_tcl_str_t timezone)
{
    if (!fits(seconds)) return extra_error(call, ESP_ERR_INVALID_SIZE);
    zone_t    zone;
    esp_err_t err = zone_of(timezone, gmt, &zone);
    if (err != ESP_OK) return extra_error(call, err);
    struct tm tm;
    pthread_mutex_lock(&clock_lock);
    bool converted = zone_tm(&zone, seconds, &tm);
    pthread_mutex_unlock(&clock_lock);
    if (!converted) return extra_error(call, ESP_ERR_INVALID_ARG);
    return dgx_tcl_return_struct(call, &tm, &tm_desc);
}

#define ZONE_TEXT 32

/* The pattern with the name of the zone, its offset and the seconds written in: strftime() knows only the zone of the program. */
static void zone_pattern(char *out, dgx_tcl_str_t format, const zone_t *zone, int dst, int64_t seconds)
{
    const char *at = format.text, *end = at + format.len;
    while (at < end) {
        char c = *at++;
        if (c != '%' || at == end) {
            *out++ = c;
            continue;
        }
        c = *at++;
        if (c == 'Z') {
            memcpy(out, zone->name[dst], zone->len[dst]);
            out += zone->len[dst];
        } else if (c == 'z') {
            int32_t minutes = abs((int)zone->offset[dst]) / 60;
            out += sprintf(out, "%c%02d%02d", zone->offset[dst] < 0 ? '-' : '+', (int)(minutes / 60), (int)(minutes % 60));
        } else if (c == 's') {
            out += sprintf(out, "%lld", (long long)seconds);
        } else {
            *out++ = '%';
            *out++ = c;
        }
    }
    *out = '\0';
}

dgx_tcl_status_t dgx_tcl_clock_format(dgx_tcl_call_t *call, int64_t seconds, dgx_tcl_str_t format, bool gmt, dgx_tcl_str_t timezone)
{
    if (!fits(seconds)) return extra_error(call, ESP_ERR_INVALID_SIZE);
    if (memchr(format.text, '\0', format.len)) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (format.len > SIZE_MAX / 128 - 1) return extra_error(call, ESP_ERR_INVALID_SIZE);
    zone_t    zone;
    esp_err_t err = zone_of(timezone, gmt, &zone);
    if (err != ESP_OK) return extra_error(call, err);
    struct tm tm;
    pthread_mutex_lock(&clock_lock);
    bool converted = zone_tm(&zone, seconds, &tm);
    pthread_mutex_unlock(&clock_lock);
    if (!converted) return extra_error(call, ESP_ERR_INVALID_ARG);
    /* A literal prefix distinguishes empty formatted text from a full buffer. */
    size_t zones = 0;
    if (!zone.system)
        for (size_t i = 0; i + 1 < format.len; ++i) zones += format.text[i] == '%';
    char *pattern = malloc(format.len + zones * ZONE_TEXT + 2);
    if (!pattern) return extra_error(call, ESP_ERR_NO_MEM);
    pattern[0] = ' ';
    if (zone.system) memcpy(pattern + 1, format.text, format.len + 1);
    else zone_pattern(pattern + 1, format, &zone, tm.tm_isdst, seconds);
    pthread_mutex_lock(&clock_lock);
    char *text = NULL;
    size_t size = 128;
    size_t max_size = (format.len + 1) * 128;
    size_t length = 0;
    bool exhausted = false;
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
    pthread_mutex_unlock(&clock_lock);
    free(pattern);
    dgx_tcl_status_t status;
    if (!length) status = extra_error(call, exhausted ? ESP_ERR_INVALID_SIZE : ESP_ERR_NO_MEM);
    else status = dgx_tcl_return_str(call, text + 1, length - 1);
    free(text);
    return status;
}

/* The fields a pattern has read; those not read stay ABSENT. */
#define ABSENT INT32_MIN

typedef struct {
    int32_t year, month, day, hour, hour12, minute, second, pm, offset;
    int64_t seconds; /* of %s, when whole is set */
    bool    whole;
} scanned_t;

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
                if (n > SECONDS_MAX) return ESP_ERR_INVALID_SIZE;
            }
            f->seconds = minus ? -n : n;
            f->whole   = true;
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

/* How far the time of a zone is ahead of UTC at that moment. */
static bool local_offset(const zone_t *zone, int64_t at, int64_t *offset)
{
    struct tm tm;
    if (!zone_tm(zone, at, &tm)) return false;
    *offset = civil_seconds(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec) - at;
    return true;
}

/*
 * The moment the clock of a zone shows `civil`. When the clock is moved back, an hour comes twice, and the first one is
 * taken; when it is moved forward, the time it skips is counted on from before the change, 02:30 becomes 03:30.
 */
static bool from_local(const zone_t *zone, int64_t civil, int64_t *at)
{
    int64_t before, after, there;
    if (!local_offset(zone, civil - 86400, &before) || !local_offset(zone, civil + 86400, &after)) return false;
    *at = civil - before;
    if (before == after) return true;
    if (!local_offset(zone, *at, &there)) return false;
    if (there == before) return true;
    if (!local_offset(zone, civil - after, &there)) return false;
    if (there == after) *at = civil - after;
    return true;
}

static esp_err_t resolve(scanned_t *f, const zone_t *zone, int64_t *result)
{
    if (f->whole) {
        *result = f->seconds;
        return ESP_OK;
    }
    if (f->year == ABSENT) {
        /* what is larger than the fields read is that of today */
        int64_t   now  = time(NULL);
        time_t    east = (time_t)(now + f->offset);
        struct tm tm;
        if (!(f->offset == ABSENT ? zone_tm(zone, now, &tm) : gmtime_r(&east, &tm) != NULL)) return ESP_ERR_INVALID_ARG;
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
    if (f->offset == ABSENT) return from_local(zone, civil, result) ? ESP_OK : ESP_ERR_INVALID_ARG;
    *result = civil - f->offset;
    return ESP_OK;
}

dgx_tcl_status_t dgx_tcl_clock_scan(dgx_tcl_call_t *call, dgx_tcl_str_t text, dgx_tcl_str_t format, bool gmt, dgx_tcl_str_t timezone)
{
    zone_t    zone;
    scanned_t f  = {ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, ABSENT, 0, false};
    reader_t  in = {text.text, text.text + text.len};
    esp_err_t err = zone_of(timezone, gmt, &zone);
    if (err == ESP_OK) err = scan_fields(&in, format.text, format.len, &f);
    if (err == ESP_OK && in.at != in.end) err = ESP_ERR_INVALID_ARG;
    int64_t seconds = 0;
    if (err == ESP_OK) {
        pthread_mutex_lock(&clock_lock);
        err = resolve(&f, &zone, &seconds);
        pthread_mutex_unlock(&clock_lock);
    }
    if (err == ESP_OK && !fits(seconds)) err = ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK) return extra_error(call, err);
    return dgx_tcl_return_int64(call, seconds);
}

/* Moves the date by days or by months; the time of day stays, and a day the month does not have becomes its last. */
static esp_err_t move_date(int64_t *at, int64_t days, int64_t months, const zone_t *zone)
{
    int64_t offset;
    if (!local_offset(zone, *at, &offset)) return ESP_ERR_INVALID_ARG;
    int64_t civil = *at + offset + days * 86400;
    if (months) {
        time_t    time = (time_t)civil;
        struct tm tm;
        if (!gmtime_r(&time, &tm)) return ESP_ERR_INVALID_ARG;
        int64_t month = (tm.tm_year + 1900) * 12LL + tm.tm_mon + months;
        if (month < 0 || month > YEAR_MAX * 12 + 11) return ESP_ERR_INVALID_SIZE;
        int32_t year = (int32_t)(month / 12), in_year = (int32_t)(month % 12) + 1;
        int32_t last = days_in_month(year, in_year);
        civil = civil_seconds(year, in_year, tm.tm_mday < last ? tm.tm_mday : last, tm.tm_hour, tm.tm_min, tm.tm_sec);
    }
    if (!fits(civil)) return ESP_ERR_INVALID_SIZE;
    return from_local(zone, civil, at) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

static esp_err_t add_term(int64_t *at, int64_t count, dgx_tcl_str_t unit, const zone_t *zone)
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
        if (count < SECONDS_MIN - SECONDS_MAX || count > SECONDS_MAX - SECONDS_MIN) return ESP_ERR_INVALID_SIZE;
        esp_err_t err = ESP_OK;
        if (units[i].seconds) *at += count * units[i].seconds;
        else err = move_date(at, count * units[i].days, count * units[i].months, zone);
        return err == ESP_OK && !fits(*at) ? ESP_ERR_INVALID_SIZE : err;
    }
    return ESP_ERR_INVALID_ARG;
}

dgx_tcl_status_t dgx_tcl_clock_add(dgx_tcl_call_t *call, int64_t seconds, dgx_tcl_list_t terms, bool gmt, dgx_tcl_str_t timezone)
{
    zone_t    zone;
    esp_err_t err = zone_of(timezone, gmt, &zone);
    if (err != ESP_OK) return extra_error(call, err);
    size_t  count = dgx_tcl_list_count(terms);
    int64_t at    = seconds;
    if (count % 2) return extra_error(call, ESP_ERR_INVALID_ARG);
    if (!fits(at)) return extra_error(call, ESP_ERR_INVALID_SIZE);
    for (size_t i = 0; i < count; i += 2) {
        int64_t          number;
        dgx_tcl_str_t    unit;
        dgx_tcl_status_t status = dgx_tcl_list_int64(call, terms, i, &number);
        if (status == DGX_TCL_OK) status = dgx_tcl_value_str(call, dgx_tcl_list_item(terms, i + 1), &unit);
        if (status != DGX_TCL_OK) return status;
        pthread_mutex_lock(&clock_lock);
        err = add_term(&at, number, unit, &zone);
        pthread_mutex_unlock(&clock_lock);
        if (err != ESP_OK) return extra_error(call, err);
    }
    return dgx_tcl_return_int64(call, at);
}

dgx_tcl_status_t dgx_tcl_extra_clock_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_clock_commands, NULL);
}
