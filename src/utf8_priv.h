#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* WebSocket text messages must be well-formed UTF-8 (RFC 6455, 8.1). */
static inline bool extra_valid_utf8(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size;) {
        uint8_t first = data[i++];
        if (first < 0x80) continue;
        unsigned count;
        uint32_t cp, minimum;
        if (first >= 0xc2 && first <= 0xdf) {count = 1; cp = first & 0x1f; minimum = 0x80;}
        else if (first >= 0xe0 && first <= 0xef) {count = 2; cp = first & 0x0f; minimum = 0x800;}
        else if (first >= 0xf0 && first <= 0xf4) {count = 3; cp = first & 7; minimum = 0x10000;}
        else return false;
        if (count > size - i) return false;
        while (count--) {
            uint8_t next = data[i++];
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
    }
    return true;
}
