/*
 * The one-shot timer of esp_timer that the linux target of ESP-IDF lacks, for the watchdog of the scripts. It is a
 * thread the scheduler of FreeRTOS does not know, so a script that never gives way does not hold it back.
 */
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <time.h>

#include "esp_timer.h"

struct esp_timer {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    struct timespec deadline;
    bool armed;
    esp_timer_cb_t callback;
    void *arg;
};

static void *count(void *arg)
{
    struct esp_timer *timer = arg;
    pthread_mutex_lock(&timer->lock);
    for (;;) {
        if (!timer->armed) {
            pthread_cond_wait(&timer->changed, &timer->lock);
            continue;
        }
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec < timer->deadline.tv_sec || (now.tv_sec == timer->deadline.tv_sec && now.tv_nsec < timer->deadline.tv_nsec)) {
            const struct timespec deadline = timer->deadline;
            pthread_cond_timedwait(&timer->changed, &timer->lock, &deadline);
            continue;
        }
        timer->armed = false;
        pthread_mutex_unlock(&timer->lock);
        timer->callback(timer->arg);
        pthread_mutex_lock(&timer->lock);
    }
    return NULL;
}

/* Weak: a version of ESP-IDF that has them for the linux target goes first. */
__attribute__((weak)) esp_err_t esp_timer_create(const esp_timer_create_args_t *config, esp_timer_handle_t *made)
{
    struct esp_timer *timer = calloc(1, sizeof *timer);
    if (!timer) return ESP_ERR_NO_MEM;
    timer->callback = config->callback;
    timer->arg = config->arg;
    pthread_mutex_init(&timer->lock, NULL);
    pthread_condattr_t clock;
    pthread_condattr_init(&clock);
    pthread_condattr_setclock(&clock, CLOCK_MONOTONIC);
    pthread_cond_init(&timer->changed, &clock);
    pthread_condattr_destroy(&clock);
    /* the signals of the scheduler are for its own threads */
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    pthread_t thread;
    const int failed = pthread_create(&thread, NULL, count, timer);
    pthread_sigmask(SIG_SETMASK, &before, NULL);
    if (failed) {
        free(timer);
        return ESP_ERR_NO_MEM;
    }
    pthread_detach(thread);
    *made = timer;
    return ESP_OK;
}

static void set(struct esp_timer *timer, bool armed, uint64_t us)
{
    pthread_mutex_lock(&timer->lock);
    clock_gettime(CLOCK_MONOTONIC, &timer->deadline);
    const uint64_t ns = timer->deadline.tv_nsec + us % 1000000 * 1000;
    timer->deadline.tv_sec += us / 1000000 + ns / 1000000000;
    timer->deadline.tv_nsec = ns % 1000000000;
    timer->armed = armed;
    pthread_cond_signal(&timer->changed);
    pthread_mutex_unlock(&timer->lock);
}

__attribute__((weak)) esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t us)
{
    set(timer, true, us);
    return ESP_OK;
}

__attribute__((weak)) esp_err_t esp_timer_stop(esp_timer_handle_t timer)
{
    set(timer, false, 0);
    return ESP_OK;
}
