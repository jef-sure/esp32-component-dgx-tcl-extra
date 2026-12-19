#pragma once

#include <stdatomic.h>
#include "extra_priv.h"

typedef struct extra_io_worker extra_io_worker_t;
typedef struct extra_io_work extra_io_work_t;
typedef struct extra_io_job extra_io_job_t;
typedef esp_err_t (*extra_io_run_t)(extra_io_job_t *job);
typedef void (*extra_io_release_t)(void *object);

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
    void *object;
    atomic_uint refs;
    atomic_bool done;
    esp_err_t error;
    size_t input_size;
    size_t output_size;
    int32_t timeout;
    int32_t argument;
    bool returns_bool;
    bool value;
    uint8_t data[];
};

/* A single worker for the live buses, created with the first bus and
 * stopped when the last bus (including its outstanding jobs) is gone. */
extra_io_worker_t *extra_io_acquire(void);
void extra_io_release(extra_io_worker_t *worker);
void extra_io_enqueue(extra_io_worker_t *worker, extra_io_work_t *work);
extra_io_job_t *extra_io_job_new(const uint8_t *input, size_t input_size, size_t output_size);
static inline uint8_t *extra_io_output(extra_io_job_t *job) { return job->data + job->input_size; }

dgx_tcl_status_t extra_io_submit(dgx_tcl_call_t *call, extra_io_worker_t *worker, extra_io_job_t *job);
dgx_tcl_status_t extra_io_resume(dgx_tcl_call_t *call);
