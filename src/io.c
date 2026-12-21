#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "io.h"

/* Network operations block for as long as a peer takes to answer. Several
 * tasks take the network queue, so one slow connection does not hold up
 * the operations of other objects unless all of them are busy. A device
 * rarely keeps more than one or two connections busy at once; an event
 * loop with non-blocking TLS would remove the limit, at the cost of a much
 * larger body of code, and can replace the pool without changing the API. */
enum { NETWORK_TASKS = 3, WAKE_MAX = 64 };

struct extra_io_worker {
    SemaphoreHandle_t wake;
    extra_io_worker_t **slot;
    /* The slot of a worker that belongs to one object. */
    extra_io_worker_t *own;
    unsigned users;
    unsigned tasks;
    extra_io_work_t *first;
    extra_io_work_t *last;
};

static pthread_mutex_t worker_lock = PTHREAD_MUTEX_INITIALIZER;
static extra_io_worker_t *current_worker;
static extra_io_worker_t *network_worker;
static extra_io_worker_t *audio_worker;

static void job_release(extra_io_job_t *job)
{
    if (atomic_fetch_sub(&job->refs, 1) == 1) free(job);
}

static void run_job(extra_io_work_t *work)
{
    extra_io_job_t *job = (extra_io_job_t *)work;
    /* A job whose script ended while it waited in the queue does not run:
     * a bus transfer the script no longer waits for must not happen later. */
    job->error = atomic_load(&job->cancelled) ? ESP_ERR_INVALID_STATE : job->run(job);
    job->release(job->object);
    atomic_store(&job->done, true);
    job_release(job);
}

static void io_task(void *arg)
{
    extra_io_worker_t *worker = arg;
    for (;;) {
        pthread_mutex_lock(&worker_lock);
        extra_io_work_t *work = worker->first;
        if (work) {
            worker->first = work->next;
            if (!worker->first) worker->last = NULL;
        } else if (!worker->users) {
            /* The last task to stop frees the worker. */
            bool last = --worker->tasks == 0;
            pthread_mutex_unlock(&worker_lock);
            if (last) {
                vSemaphoreDelete(worker->wake);
                free(worker);
            }
            vTaskDelete(NULL);
            return;
        }
        pthread_mutex_unlock(&worker_lock);
        if (work) work->run(work);
        else xSemaphoreTake(worker->wake, portMAX_DELAY);
    }
}

/* Called with worker_lock held: the tasks wait for it until the worker is set up. */
static extra_io_worker_t *create_worker(extra_io_worker_t **slot, const char *name, uint32_t stack, unsigned count)
{
    extra_io_worker_t *worker = calloc(1, sizeof *worker);
    if (!worker) return NULL;
    worker->wake = xSemaphoreCreateCounting(WAKE_MAX, 0);
    if (worker->wake) {
        for (unsigned i = 0; i < count; ++i) {
            TaskHandle_t task;
            if (xTaskCreate(io_task, name, stack, worker, tskIDLE_PRIORITY + 1, &task) == pdPASS) ++worker->tasks;
        }
    }
    if (!worker->tasks) {
        if (worker->wake) vSemaphoreDelete(worker->wake);
        free(worker);
        return NULL;
    }
    worker->slot = slot ? slot : &worker->own;
    *worker->slot = worker;
    return worker;
}

static extra_io_worker_t *acquire_worker(extra_io_worker_t **slot, const char *name, uint32_t stack, unsigned count)
{
    pthread_mutex_lock(&worker_lock);
    extra_io_worker_t *worker = *slot ? *slot : create_worker(slot, name, stack, count);
    if (worker) worker->users++;
    pthread_mutex_unlock(&worker_lock);
    return worker;
}

extra_io_worker_t *extra_io_acquire(void)
{
    return acquire_worker(&current_worker, "tcl_extra_io", 4096, 1);
}

extra_io_worker_t *extra_io_acquire_network(void)
{
    /* HTTPS and wss:// run the TLS handshake here; with 4096 bytes it
     * overflowed the stack on ESP32-S3 and left under 100 bytes on ESP32. */
    return acquire_worker(&network_worker, "tcl_extra_net", 8192, NETWORK_TASKS);
}

extra_io_worker_t *extra_io_acquire_audio(void)
{
    return acquire_worker(&audio_worker, "tcl_extra_audio", 4096, 1);
}

extra_io_worker_t *extra_io_worker_new(const char *name, uint32_t stack)
{
    pthread_mutex_lock(&worker_lock);
    extra_io_worker_t *worker = create_worker(NULL, name, stack, 1);
    if (worker) worker->users = 1;
    pthread_mutex_unlock(&worker_lock);
    return worker;
}

void extra_io_release(extra_io_worker_t *worker)
{
    pthread_mutex_lock(&worker_lock);
    if (--worker->users == 0) {
        *worker->slot = NULL;
        /* Wake every task: each finishes the queue and stops. */
        for (unsigned i = 0; i < worker->tasks; ++i) xSemaphoreGive(worker->wake);
    }
    pthread_mutex_unlock(&worker_lock);
}

extra_io_job_t *extra_io_job_new(const uint8_t *input, size_t input_size, size_t output_size)
{
    if (input_size > SIZE_MAX - sizeof(extra_io_job_t) || output_size > SIZE_MAX - sizeof(extra_io_job_t) - input_size)
        return NULL;
    extra_io_job_t *job = calloc(1, sizeof *job + input_size + output_size);
    if (!job) return NULL;
    atomic_init(&job->refs, 2);
    atomic_init(&job->done, false);
    atomic_init(&job->cancelled, false);
    job->input_size = input_size;
    job->output_size = output_size;
    if (input && input_size) memcpy(job->data, input, input_size);
    return job;
}

void extra_io_enqueue(extra_io_worker_t *worker, extra_io_work_t *work)
{
    pthread_mutex_lock(&worker_lock);
    work->next = NULL;
    if (worker->last) worker->last->next = work;
    else worker->first = work;
    worker->last = work;
    xSemaphoreGive(worker->wake);
    pthread_mutex_unlock(&worker_lock);
}

dgx_tcl_status_t extra_io_submit(dgx_tcl_call_t *call, extra_io_worker_t *worker, extra_io_job_t *job)
{
    call->state = (uintptr_t)job;
    job->work.run = run_job;
    extra_io_enqueue(worker, &job->work);
    return dgx_tcl_wait_ms(call, 1);
}

dgx_tcl_status_t extra_io_resume(dgx_tcl_call_t *call)
{
    extra_io_job_t *job = (extra_io_job_t *)call->state;
    if (call->entry == DGX_TCL_ENTRY_CANCEL) {
        if (job) {
            atomic_store(&job->cancelled, true);
            job_release(job);
        }
        call->state = 0;
        return DGX_TCL_OK;
    }
    if (!atomic_load(&job->done)) return dgx_tcl_wait_ms(call, 1);
    dgx_tcl_status_t status = DGX_TCL_OK;
    if (job->error != ESP_OK) status = extra_error(call, job->error);
    else if (job->result) status = job->result(call, job);
    else if (job->returns_bool) status = dgx_tcl_return_bool(call, job->value);
    else if (job->output_size) status = dgx_tcl_return_bytes(call, extra_io_output(job), job->output_size);
    job_release(job);
    call->state = 0;
    return status;
}
