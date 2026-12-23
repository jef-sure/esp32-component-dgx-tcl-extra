#pragma once
#include <errno.h>

/* On the linux target the tick of FreeRTOS interrupts a call that waits. */
#define UNINTERRUPTED(call) ({                          \
    int result_;                                        \
    do {result_ = (call);} while (result_ < 0 && errno == EINTR); \
    result_;                                            \
})
