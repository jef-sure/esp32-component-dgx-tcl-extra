#pragma once
#include <stdbool.h>
#include <sys/time.h>

/* The computer keeps its own time. */
static inline bool esp_sntp_enabled(void) {return false;}
