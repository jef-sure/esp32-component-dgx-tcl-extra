#pragma once

#include <stddef.h>
#include <stdatomic.h>
#include "extra_priv.h"

/* On the linux target a call that blocks and a lock of the C library, that of
 * malloc() for one, are not known to FreeRTOS: a task that waits in one keeps
 * the tasks of lower priority from running. Every task of the component has
 * this priority there, so they take turns. */
#define EXTRA_LINUX_TASK_PRIORITY (tskIDLE_PRIORITY + 1)

typedef struct extra_io_worker extra_io_worker_t;
typedef struct extra_io_work extra_io_work_t;
typedef struct extra_io_job extra_io_job_t;
typedef esp_err_t (*extra_io_run_t)(extra_io_job_t *job);
typedef void (*extra_io_release_t)(void *object);
typedef dgx_tcl_status_t (*extra_io_result_t)(dgx_tcl_call_t *call, extra_io_job_t *job);

struct extra_io_work {
    extra_io_work_t *next;
    void (*run)(extra_io_work_t *work);
};

/* The worker and the waiting call each hold a reference. Buffers belong
 * to the job so cancellation never leaves a driver using a Tcl value. */
struct extra_io_job {
    extra_io_work_t work;
    extra_io_run_t run;
    extra_io_release_t release;
    extra_io_result_t result;
    void *object;
    atomic_uint refs;
    atomic_bool done;
    atomic_bool cancelled;
    esp_err_t error;
    size_t input_size;
    size_t output_size;
    int32_t timeout;
    int32_t argument;
    bool returns_bool;
    bool value;
    _Alignas(max_align_t) uint8_t data[];
};

/* A single worker for the live buses, created with the first bus and
 * stopped when the last bus (including its outstanding jobs) is gone. */
extra_io_worker_t *extra_io_acquire(void);
/* Network calls can take seconds; keep their work off the peripheral queue.
 * Several tasks take the network queue, so work queued by one object may
 * run at the same time as its earlier work: an object that queues more
 * than one job or work item at a time must serialize them itself. */
extra_io_worker_t *extra_io_acquire_network(void);
/* Playback has its own queue so a long clip does not delay a bus transfer. */
extra_io_worker_t *extra_io_acquire_audio(void);
/* A worker of its own for one object, released like a shared one: each
 * I2S receiver reads in its own task, beside playback and other receivers. */
extra_io_worker_t *extra_io_worker_new(const char *name, uint32_t stack);
void extra_io_release(extra_io_worker_t *worker);
void extra_io_enqueue(extra_io_worker_t *worker, extra_io_work_t *work);
extra_io_job_t *extra_io_job_new(const uint8_t *input, size_t input_size, size_t output_size);
static inline uint8_t *extra_io_output(extra_io_job_t *job) { return job->data + job->input_size; }

dgx_tcl_status_t extra_io_submit(dgx_tcl_call_t *call, extra_io_worker_t *worker, extra_io_job_t *job);
dgx_tcl_status_t extra_io_resume(dgx_tcl_call_t *call);
