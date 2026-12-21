#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "io.h"

struct extra_io_worker {
    TaskHandle_t task;
    extra_io_worker_t **slot;
    /* The slot of a worker that belongs to one object. */
    extra_io_worker_t *own;
    unsigned users;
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
        bool stop = !worker->users;
        if (work) {
            worker->first = work->next;
            if (!worker->first) worker->last = NULL;
        }
        pthread_mutex_unlock(&worker_lock);
        if (work) {
            work->run(work);
        } else if (stop) {
            free(worker);
            vTaskDelete(NULL);
            return;
        } else {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
    }
}

static extra_io_worker_t *acquire_worker(extra_io_worker_t **slot, const char *name, uint32_t stack)
{
    pthread_mutex_lock(&worker_lock);
    if (!*slot) {
        extra_io_worker_t *worker = calloc(1, sizeof *worker);
        if (worker) {
            worker->slot = slot;
            if (xTaskCreate(io_task, name, stack, worker, tskIDLE_PRIORITY + 1, &worker->task) == pdPASS)
                *slot = worker;
            else free(worker);
        }
    }
    extra_io_worker_t *worker = *slot;
    if (worker) worker->users++;
    pthread_mutex_unlock(&worker_lock);
    return worker;
}

extra_io_worker_t *extra_io_acquire(void)
{
    return acquire_worker(&current_worker, "tcl_extra_io", 4096);
}

extra_io_worker_t *extra_io_acquire_network(void)
{
    /* HTTPS and wss:// run the TLS handshake here; with 4096 bytes it
     * overflowed the stack on ESP32-S3 and left under 100 bytes on ESP32. */
    return acquire_worker(&network_worker, "tcl_extra_net", 8192);
}

extra_io_worker_t *extra_io_acquire_audio(void)
{
    return acquire_worker(&audio_worker, "tcl_extra_audio", 4096);
}

extra_io_worker_t *extra_io_worker_new(const char *name, uint32_t stack)
{
    pthread_mutex_lock(&worker_lock);
    extra_io_worker_t *worker = calloc(1, sizeof *worker);
    if (worker) {
        worker->slot = &worker->own;
        if (xTaskCreate(io_task, name, stack, worker, tskIDLE_PRIORITY + 1, &worker->task) == pdPASS) {
            worker->own = worker;
            worker->users = 1;
        } else {
            free(worker);
            worker = NULL;
        }
    }
    pthread_mutex_unlock(&worker_lock);
    return worker;
}

void extra_io_release(extra_io_worker_t *worker)
{
    pthread_mutex_lock(&worker_lock);
    if (--worker->users == 0) {
        *worker->slot = NULL;
        xTaskNotifyGive(worker->task);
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
    xTaskNotifyGive(worker->task);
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
