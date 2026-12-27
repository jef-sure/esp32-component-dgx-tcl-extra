/*
 * JSON read where it lies, without a tree of it in memory, and JSON written with the types the script names.
 *
 * A text is checked whole before anything is taken out of it, so that an answer cut short is an error and not a part of
 * the data; what walks it afterwards relies on that.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "extra_json_tcl.h"
#include "utf8_priv.h"

/* The brackets open at once: a bit of a word for each, so that the stack is the same however deep the text. */
#define LEVELS 64

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    bool too_deep;
} reader_t;

typedef struct {
    char *data;
    size_t len;
    size_t size;
    bool no_memory;
} writer_t;

/* ---- Reading ---- */

/* The next byte past white space; -1 at the end. */
static int peek(reader_t *r)
{
    while (r->pos < r->len && (r->text[r->pos] == ' ' || r->text[r->pos] == '\t' || r->text[r->pos] == '\n' || r->text[r->pos] == '\r')) ++r->pos;
    return r->pos < r->len ? (unsigned char)r->text[r->pos] : -1;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool pass_string(reader_t *r)
{
    if (peek(r) != '"') return false;
    ++r->pos;
    while (r->pos < r->len) {
        unsigned char c = r->text[r->pos];
        if (c < 0x20) return false;
        ++r->pos;
        if (c == '"') return true;
        if (c != '\\') continue;
        if (r->pos == r->len) return false;
        c = r->text[r->pos];
        if (!c || !strchr("\"\\/bfnrtu", c)) return false;
        ++r->pos;
        for (int i = 0; c == 'u' && i < 4; ++i, ++r->pos) {
            if (r->pos == r->len || hex_digit(r->text[r->pos]) < 0) return false;
        }
    }
    return false;
}

static size_t pass_digits(reader_t *r)
{
    size_t from = r->pos;
    while (r->pos < r->len && r->text[r->pos] >= '0' && r->text[r->pos] <= '9') ++r->pos;
    return r->pos - from;
}

static bool pass_byte(reader_t *r, char one, char other)
{
    if (r->pos == r->len || (r->text[r->pos] != one && r->text[r->pos] != other)) return false;
    ++r->pos;
    return true;
}

static bool pass_number(reader_t *r)
{
    pass_byte(r, '-', '-');
    size_t first = r->pos;
    size_t whole = pass_digits(r);
    if (!whole || (whole > 1 && r->text[first] == '0')) return false;
    if (pass_byte(r, '.', '.') && !pass_digits(r)) return false;
    if (pass_byte(r, 'e', 'E')) {
        pass_byte(r, '+', '-');
        if (!pass_digits(r)) return false;
    }
    return true;
}

static bool pass_word(reader_t *r, const char *word)
{
    size_t len = strlen(word);
    if (r->len - r->pos < len || memcmp(r->text + r->pos, word, len)) return false;
    r->pos += len;
    return true;
}

static bool pass_key(reader_t *r)
{
    if (!pass_string(r) || peek(r) != ':') return false;
    ++r->pos;
    return true;
}

/* Any value, its syntax checked; the reader is left past it, or at the byte that is wrong. */
static bool pass_value(reader_t *r)
{
    uint64_t objects = 0;
    unsigned open = 0;
    for (;;) {
        int c = peek(r);
        if (c == '{' || c == '[') {
            if (open == LEVELS) {
                r->too_deep = true;
                return false;
            }
            ++r->pos;
            if (peek(r) != (c == '{' ? '}' : ']')) {
                objects = c == '{' ? objects | UINT64_C(1) << open : objects & ~(UINT64_C(1) << open);
                ++open;
                if (c == '{' && !pass_key(r)) return false;
                continue;
            }
            ++r->pos;
        } else if (c == '"') {
            if (!pass_string(r)) return false;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            if (!pass_number(r)) return false;
        } else if (!pass_word(r, c == 't' ? "true" : c == 'f' ? "false" : "null")) {
            return false;
        }
        /* the brackets this value closes, then the next member */
        for (;;) {
            if (!open) return true;
            bool object = objects >> (open - 1) & 1;
            c = peek(r);
            if (c == ',') {
                ++r->pos;
                if (object && !pass_key(r)) return false;
                break;
            }
            if (c != (object ? '}' : ']')) return false;
            ++r->pos;
            --open;
        }
    }
}

static uint32_t hex4(const char *text)
{
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) value = value << 4 | (uint32_t)hex_digit(text[i]);
    return value;
}

/* The next byte or escape of a checked string, as UTF-8 in out: how many bytes. Half of a surrogate pair is no character
 * and becomes U+FFFD. */
static size_t next_character(const char **text, char out[4])
{
    char c = *(*text)++;
    if (c != '\\') {
        out[0] = c;
        return 1;
    }
    c = *(*text)++;
    if (c != 'u') {
        static const char names[] = "bfnrt", bytes[] = "\b\f\n\r\t";
        const char *name = strchr(names, c);
        out[0] = name ? bytes[name - names] : c;
        return 1;
    }
    uint32_t cp = hex4(*text);
    *text += 4;
    if (cp >= 0xd800 && cp <= 0xdfff) {
        uint32_t low = cp <= 0xdbff && (*text)[0] == '\\' && (*text)[1] == 'u' ? hex4(*text + 2) : 0;
        if (low >= 0xdc00 && low <= 0xdfff) {
            cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
            *text += 6;
        } else {
            cp = 0xfffd;
        }
    }
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    size_t count = cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    for (size_t i = count - 1; i; --i, cp >>= 6) out[i] = (char)(0x80 | (cp & 0x3f));
    out[0] = (char)((count == 2 ? 0xc0 : count == 3 ? 0xe0 : 0xf0) | cp);
    return count;
}

/* Whether the checked string, from its opening quote to past its closing one, is the key. */
static bool same_key(const char *string, const char *end, dgx_tcl_str_t key)
{
    size_t at = 0;
    for (++string, --end; string < end;) {
        char bytes[4];
        size_t count = next_character(&string, bytes);
        if (count > key.len - at || memcmp(key.text + at, bytes, count)) return false;
        at += count;
    }
    return at == key.len;
}

static dgx_tcl_status_t json_error(dgx_tcl_call_t *call, const char *message, const char *name, size_t number)
{
    return dgx_tcl_error_code(call, message, "JSON", name, (int32_t)number);
}

/* The text of a value. Bytes from a network or a file are UTF-8 there, while Tcl has a character for each byte: bytes
 * that are well-formed UTF-8 are read as it, any other value as the text it is. */
static dgx_tcl_status_t text_of(dgx_tcl_call_t *call, dgx_tcl_value_t value, dgx_tcl_str_t *text)
{
    dgx_tcl_bytes_t bytes;
    if (dgx_tcl_value_bytes(call, value, &bytes) == DGX_TCL_OK && extra_valid_utf8(bytes.data, bytes.len)) {
        *text = (dgx_tcl_str_t){(const char *)bytes.data, bytes.len};
        return DGX_TCL_OK;
    }
    return dgx_tcl_value_str(call, value, text);
}

/* A value that is one whole JSON text: the reader at its first byte, its end being the end of the value. */
static dgx_tcl_status_t open_text(dgx_tcl_call_t *call, dgx_tcl_value_t value, reader_t *r)
{
    dgx_tcl_str_t text;
    if (text_of(call, value, &text) != DGX_TCL_OK) return DGX_TCL_ERROR;
    *r = (reader_t){.text = text.text, .len = text.len};
    peek(r);
    size_t start = r->pos;
    bool good = pass_value(r);
    size_t end = r->pos;
    if (!good || peek(r) != -1) {
        char message[48];
        snprintf(message, sizeof message, r->too_deep ? "JSON nested too deep at byte %u" : "not JSON at byte %u", (unsigned)r->pos);
        return json_error(call, message, r->too_deep ? "DEPTH" : "SYNTAX", r->pos);
    }
    r->pos = start;
    r->len = end;
    return DGX_TCL_OK;
}

/* The reader from an array or an object to its member: false when it has none. */
static bool enter(reader_t *r, dgx_tcl_str_t name)
{
    int c = r->text[r->pos];
    if (c != '{' && c != '[') return false;
    uint32_t left = 0;
    if (c == '[') {
        if (!name.len || name.len > 9 || (name.len > 1 && name.text[0] == '0')) return false;
        for (size_t i = 0; i < name.len; ++i) {
            if (name.text[i] < '0' || name.text[i] > '9') return false;
            left = left * 10 + (uint32_t)(name.text[i] - '0');
        }
    }
    bool found = false;
    size_t start = 0, end = 0;
    ++r->pos;
    if (peek(r) == '}' || peek(r) == ']') return false;
    do {
        bool wanted = c == '[' && !left--;
        if (c == '{') {
            peek(r);
            size_t key = r->pos;
            pass_string(r);
            /* of two members with one key the last counts, as in a dictionary */
            wanted = same_key(r->text + key, r->text + r->pos, name);
            peek(r);
            ++r->pos;
        }
        peek(r);
        size_t from = r->pos;
        pass_value(r);
        if (wanted) {
            found = true;
            start = from;
            end = r->pos;
            if (c == '[') break;
        }
    } while (peek(r) == ',' && ++r->pos);
    r->pos = start;
    r->len = end;
    return found;
}

/* The value a path leads to; without found a path that leads nowhere is an error. */
static dgx_tcl_status_t find(dgx_tcl_call_t *call, dgx_tcl_value_t text, dgx_tcl_list_t path, reader_t *r, bool *found)
{
    if (open_text(call, text, r) != DGX_TCL_OK) return DGX_TCL_ERROR;
    size_t count = dgx_tcl_list_count(path);
    for (size_t i = 0; i < count; ++i) {
        dgx_tcl_str_t name;
        if (dgx_tcl_value_str(call, dgx_tcl_list_item(path, i), &name) != DGX_TCL_OK) return DGX_TCL_ERROR;
        if (enter(r, name)) continue;
        if (found) {
            *found = false;
            return DGX_TCL_OK;
        }
        char message[96];
        if (name.len <= 48 && !memchr(name.text, '\0', name.len)) snprintf(message, sizeof message, "no \"%.*s\" in the JSON", (int)name.len, name.text);
        else snprintf(message, sizeof message, "no element %u of the path in the JSON", (unsigned)i);
        return json_error(call, message, "NOTFOUND", i);
    }
    if (found) *found = true;
    return DGX_TCL_OK;
}

/* A value as the result, or as an element of it. */
static dgx_tcl_status_t give(dgx_tcl_call_t *call, const char *text, size_t len, bool append)
{
    dgx_tcl_status_t (*give_text)(dgx_tcl_call_t *, const char *, size_t) = append ? dgx_tcl_append_str : dgx_tcl_return_str;
    dgx_tcl_status_t (*give_int)(dgx_tcl_call_t *, int32_t) = append ? dgx_tcl_append_int : dgx_tcl_return_int;
    if (text[0] == '"') {
        if (!memchr(text, '\\', len)) return give_text(call, text + 1, len - 2);
        /* an escape is longer than what it stands for */
        char *out = malloc(len);
        if (!out) return extra_error(call, ESP_ERR_NO_MEM);
        size_t made = 0;
        for (const char *end = text++ + len - 1; text < end;) {
            char bytes[4];
            size_t count = next_character(&text, bytes);
            memcpy(out + made, bytes, count);
            made += count;
        }
        dgx_tcl_status_t status = give_text(call, out, made);
        free(out);
        return status;
    }
    if (text[0] == 't' || text[0] == 'f') return give_int(call, text[0] == 't');
    if (text[0] == 'n') return give_text(call, DGX_TCL_LIT(""));
    if (text[0] != '{' && text[0] != '[' && len <= 11) {
        /* an integer of Tcl, unless its text would change: -0 */
        int64_t number = 0;
        size_t i = text[0] == '-';
        for (; i < len && text[i] >= '0' && text[i] <= '9'; ++i) number = number * 10 + (text[i] - '0');
        if (text[0] == '-') number = -number;
        if (i == len && number >= INT32_MIN && number <= INT32_MAX && (number || len == 1)) return give_int(call, (int32_t)number);
    }
    return give_text(call, text, len);
}

dgx_tcl_status_t dgx_tcl_json_get(dgx_tcl_call_t *call, dgx_tcl_value_t text, dgx_tcl_list_t path)
{
    reader_t r;
    if (find(call, text, path, &r, NULL) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return give(call, r.text + r.pos, r.len - r.pos, false);
}

dgx_tcl_status_t dgx_tcl_json_exists(dgx_tcl_call_t *call, dgx_tcl_value_t text, dgx_tcl_list_t path)
{
    reader_t r;
    bool found;
    if (find(call, text, path, &r, &found) != DGX_TCL_OK) return DGX_TCL_ERROR;
    return dgx_tcl_return_bool(call, found);
}

dgx_tcl_status_t dgx_tcl_json_type(dgx_tcl_call_t *call, dgx_tcl_value_t text, dgx_tcl_list_t path)
{
    reader_t r;
    if (find(call, text, path, &r, NULL) != DGX_TCL_OK) return DGX_TCL_ERROR;
    switch (r.text[r.pos]) {
    case '{': return dgx_tcl_return_str(call, DGX_TCL_LIT("object"));
    case '[': return dgx_tcl_return_str(call, DGX_TCL_LIT("array"));
    case '"': return dgx_tcl_return_str(call, DGX_TCL_LIT("string"));
    case 't':
    case 'f': return dgx_tcl_return_str(call, DGX_TCL_LIT("bool"));
    case 'n': return dgx_tcl_return_str(call, DGX_TCL_LIT("null"));
    default: return dgx_tcl_return_str(call, DGX_TCL_LIT("number"));
    }
}

dgx_tcl_status_t dgx_tcl_json_items(dgx_tcl_call_t *call, dgx_tcl_value_t text, dgx_tcl_list_t path)
{
    reader_t r;
    if (find(call, text, path, &r, NULL) != DGX_TCL_OK) return DGX_TCL_ERROR;
    char c = r.text[r.pos];
    if (c != '{' && c != '[') return json_error(call, "neither an array nor an object of JSON", "TYPE", 0);
    ++r.pos;
    if (peek(&r) == '}' || peek(&r) == ']') return DGX_TCL_OK;
    do {
        peek(&r);
        size_t start = r.pos;
        if (c == '{') {
            pass_string(&r);
            if (give(call, r.text + start, r.pos - start, true) != DGX_TCL_OK) return DGX_TCL_ERROR;
            peek(&r);
            ++r.pos;
            peek(&r);
            start = r.pos;
        }
        pass_value(&r);
        if (give(call, r.text + start, r.pos - start, true) != DGX_TCL_OK) return DGX_TCL_ERROR;
    } while (peek(&r) == ',' && ++r.pos);
    return DGX_TCL_OK;
}

/* ---- Writing ---- */

static void put(writer_t *w, const char *text, size_t len)
{
    if (w->no_memory) return;
    if (len > w->size - w->len) {
        size_t size = w->size ? w->size : 64;
        while (size - w->len < len) size *= 2;
        char *data = realloc(w->data, size);
        if (!data) {
            w->no_memory = true;
            return;
        }
        w->data = data;
        w->size = size;
    }
    memcpy(w->data + w->len, text, len);
    w->len += len;
}

static void put_unit(writer_t *w, uint32_t unit)
{
    char text[7];
    snprintf(text, sizeof text, "\\u%04x", (unsigned)(unit & 0xffff));
    put(w, text, 6);
}

/* Well-formed UTF-8 with every character past ASCII as \u: the same text then reads the same as characters and as bytes,
 * which is what the network commands take. */
static void put_ascii(writer_t *w, const char *text, size_t len, bool escape)
{
    size_t plain = 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = text[i];
        if (c < 0x80 && (!escape || (c >= 0x20 && c != '"' && c != '\\'))) {
            ++i;
            continue;
        }
        put(w, text + plain, i - plain);
        if (c < 0x80) {
            static const char bytes[] = "\"\\\b\f\n\r\t", names[] = "\"\\bfnrt";
            const char *byte = c ? strchr(bytes, c) : NULL;
            if (byte) put(w, (char[]){'\\', names[byte - bytes]}, 2);
            else put_unit(w, c);
            ++i;
        } else {
            size_t more = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            uint32_t cp = c & (0x3f >> more);
            for (++i; more && i < len; --more, ++i) cp = cp << 6 | (text[i] & 0x3f);
            if (cp >= 0x10000) {
                put_unit(w, 0xd800 + ((cp - 0x10000) >> 10));
                cp = 0xdc00 + (cp & 0x3ff);
            }
            put_unit(w, cp);
        }
        plain = i;
    }
    put(w, text + plain, len - plain);
}

static dgx_tcl_status_t put_string(dgx_tcl_call_t *call, writer_t *w, dgx_tcl_value_t value)
{
    dgx_tcl_str_t text;
    if (text_of(call, value, &text) != DGX_TCL_OK) return DGX_TCL_ERROR;
    put(w, "\"", 1);
    put_ascii(w, text.text, text.len, true);
    put(w, "\"", 1);
    return DGX_TCL_OK;
}

static dgx_tcl_status_t put_value(dgx_tcl_call_t *call, writer_t *w, dgx_tcl_json_type_t type, dgx_tcl_value_t value)
{
    switch (type) {
    case DGX_TCL_JSON_TYPE_STRING: return put_string(call, w, value);
    case DGX_TCL_JSON_TYPE_NUMBER: {
        dgx_tcl_str_t text;
        if (dgx_tcl_value_str(call, value, &text) != DGX_TCL_OK) return DGX_TCL_ERROR;
        reader_t r = {.text = text.text, .len = text.len};
        if (!pass_number(&r) || r.pos != r.len) return json_error(call, "not a number of JSON", "NUMBER", r.pos);
        put(w, text.text, text.len);
        return DGX_TCL_OK;
    }
    case DGX_TCL_JSON_TYPE_BOOL: {
        bool yes;
        if (dgx_tcl_value_bool(call, value, &yes) != DGX_TCL_OK) return DGX_TCL_ERROR;
        put(w, yes ? "true" : "false", yes ? 4 : 5);
        return DGX_TCL_OK;
    }
    case DGX_TCL_JSON_TYPE_JSON: {
        reader_t r;
        if (open_text(call, value, &r) != DGX_TCL_OK) return DGX_TCL_ERROR;
        put_ascii(w, r.text + r.pos, r.len - r.pos, false);
        return DGX_TCL_OK;
    }
    }
    return extra_error(call, ESP_ERR_INVALID_ARG);
}

static dgx_tcl_status_t finish(dgx_tcl_call_t *call, writer_t *w, dgx_tcl_status_t status)
{
    if (status == DGX_TCL_OK) status = w->no_memory ? extra_error(call, ESP_ERR_NO_MEM) : dgx_tcl_return_str(call, w->data, w->len);
    free(w->data);
    return status;
}

dgx_tcl_status_t dgx_tcl_json_value(dgx_tcl_call_t *call, dgx_tcl_json_type_t type, dgx_tcl_value_t value)
{
    writer_t w = {0};
    return finish(call, &w, put_value(call, &w, type, value));
}

dgx_tcl_status_t dgx_tcl_json_array(dgx_tcl_call_t *call, dgx_tcl_json_type_t type, dgx_tcl_list_t values)
{
    writer_t w = {0};
    dgx_tcl_status_t status = DGX_TCL_OK;
    size_t count = dgx_tcl_list_count(values);
    put(&w, "[", 1);
    for (size_t i = 0; i < count && status == DGX_TCL_OK && !w.no_memory; ++i) {
        if (i) put(&w, ",", 1);
        status = put_value(call, &w, type, dgx_tcl_list_item(values, i));
    }
    put(&w, "]", 1);
    return finish(call, &w, status);
}

dgx_tcl_status_t dgx_tcl_json_object(dgx_tcl_call_t *call, dgx_tcl_list_t members)
{
    static const struct {
        const char *name;
        dgx_tcl_json_type_t type;
    } types[] = {
        {"string", DGX_TCL_JSON_TYPE_STRING},
        {"number", DGX_TCL_JSON_TYPE_NUMBER},
        {"bool", DGX_TCL_JSON_TYPE_BOOL},
        {"json", DGX_TCL_JSON_TYPE_JSON},
    };
    size_t count = dgx_tcl_list_count(members);
    if (count % 3) return json_error(call, "members of an object must be: key type value ...", "MEMBERS", count);
    writer_t w = {0};
    dgx_tcl_status_t status = DGX_TCL_OK;
    put(&w, "{", 1);
    for (size_t i = 0; i < count && status == DGX_TCL_OK && !w.no_memory; i += 3) {
        dgx_tcl_str_t name;
        if (i) put(&w, ",", 1);
        status = put_string(call, &w, dgx_tcl_list_item(members, i));
        put(&w, ":", 1);
        if (status == DGX_TCL_OK) status = dgx_tcl_value_str(call, dgx_tcl_list_item(members, i + 1), &name);
        if (status != DGX_TCL_OK) break;
        size_t t = 0;
        while (t < sizeof types / sizeof *types && (strlen(types[t].name) != name.len || memcmp(types[t].name, name.text, name.len))) ++t;
        if (t == sizeof types / sizeof *types) status = json_error(call, "the type of a member must be string, number, bool, or json", "TYPE", i + 1);
        else status = put_value(call, &w, types[t].type, dgx_tcl_list_item(members, i + 2));
    }
    put(&w, "}", 1);
    return finish(call, &w, status);
}

dgx_tcl_status_t dgx_tcl_extra_json_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_json_commands, NULL);
}
