#include "header/sampler.h"

#include "header/history.h"
#include "header/logger.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct GpuSampler {
    GpuBackend *backend;
    uint32_t interval_ms;

    pthread_t thread;
    bool started;
    atomic_bool stop_requested;

    pthread_mutex_t mutex;
    pthread_cond_t condition;

    GpuSnapshot current;
    GpuSnapshot next;
    GpuHistory histories[GPUTOP_MAX_DEVICES];
};

static GpuTopError poll_once(GpuSampler *sampler, GpuSnapshot *snapshot)
{
    GpuTopError error;
    size_t i;

    memset(snapshot, 0, sizeof(*snapshot));

    /* rediscover driver bind, hotplug and vanish recover */
    error = sampler->backend->ops->discover(
        sampler->backend,
        snapshot->devices,
        GPUTOP_MAX_DEVICES,
        &snapshot->device_count
    );

    if (error != GPUTOP_OK) {
        gputop_log_error("sampler discover: %s", gputop_strerror(error));
        return error;
    }

    if (snapshot->device_count > GPUTOP_MAX_DEVICES) {
        snapshot->device_count = GPUTOP_MAX_DEVICES;
    }

    for (i = 0; i < snapshot->device_count; i++) {
        GpuTelemetry *telemetry = &snapshot->telemetry[i];

        error = sampler->backend->ops->read_telemetry(
            sampler->backend,
            &snapshot->devices[i],
            telemetry
        );

        if (error == GPUTOP_ERROR_DEVICE_LOST ||
            error == GPUTOP_ERROR_DEVICE_NOT_FOUND) {
            snapshot->states[i] = GPU_DEVICE_LOST;
        } else if (error != GPUTOP_OK ||
                   !(telemetry->utilization_valid ||
                     telemetry->temperature_valid ||
                     telemetry->power_valid ||
                     telemetry->memory.valid)) {
            snapshot->states[i] = GPU_DEVICE_DEGRADED;

            if (error != GPUTOP_OK) {
                gputop_log_error("sampler telemetry[%zu]: %s",
                                 i,
                                 gputop_strerror(error));
            }
        } else {
            snapshot->states[i] = GPU_DEVICE_READY;
        }

        error = sampler->backend->ops->read_processes(
            sampler->backend,
            &snapshot->devices[i],
            snapshot->processes[i],
            GPUTOP_MAX_PROCESSES,
            &snapshot->process_counts[i]
        );

        if (error != GPUTOP_OK) {
            snapshot->process_counts[i] = 0;
            gputop_log_error("sampler processes[%zu]: %s",
                             i,
                             gputop_strerror(error));
        }
    }

    return GPUTOP_OK;
}

static void wait_interval(GpuSampler *sampler)
{
    struct timespec deadline;
    int result;

    clock_gettime(CLOCK_MONOTONIC, &deadline);
    deadline.tv_sec += sampler->interval_ms / 1000;
    deadline.tv_nsec +=
        (long)(sampler->interval_ms % 1000) * 1000000L;

    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }

    pthread_mutex_lock(&sampler->mutex);

    while (!atomic_load(&sampler->stop_requested)) {
        result = pthread_cond_timedwait(
            &sampler->condition,
            &sampler->mutex,
            &deadline
        );

        if (result == ETIMEDOUT || result != 0) {
            break;
        }
    }

    pthread_mutex_unlock(&sampler->mutex);
}

static void *sampler_thread(void *argument)
{
    GpuSampler *sampler = argument;
    size_t i;

    while (!atomic_load(&sampler->stop_requested)) {
        if (poll_once(sampler, &sampler->next) == GPUTOP_OK) {
            pthread_mutex_lock(&sampler->mutex);
            sampler->current = sampler->next;
            sampler->current.sequence++;

            for (i = 0; i < sampler->current.device_count; i++) {
                /* a failed historyu push must not kill sampling */ 
                (void)gputop_history_push(
                    &sampler->histories[i],
                    &sampler->current.telemetry[i]
                );
            }

            pthread_mutex_unlock(&sampler->mutex);
        }

        wait_interval(sampler);
    }

    return NULL;
}

GpuTopError gputop_sampler_create(
    GpuBackend *backend,
    uint32_t interval_ms,
    size_t history_capacity,
    GpuSampler **output)
{
    GpuSampler *sampler;
    pthread_condattr_t attributes;
    size_t i;

    if (backend == NULL || backend->ops == NULL ||
        backend->ops->discover == NULL ||
        backend->ops->read_telemetry == NULL ||
        backend->ops->read_processes == NULL ||
        interval_ms == 0 ||
        history_capacity == 0 ||
        output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    sampler = calloc(1, sizeof(*sampler));

    if (sampler == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    sampler->backend = backend;
    sampler->interval_ms = interval_ms;
    atomic_init(&sampler->stop_requested, false);

    if (pthread_mutex_init(&sampler->mutex, NULL) != 0) {
        free(sampler);
        return GPUTOP_ERROR_BACKEND;
    }

    pthread_condattr_init(&attributes);
    pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);

    if (pthread_cond_init(&sampler->condition, &attributes) != 0) {
        pthread_condattr_destroy(&attributes);
        pthread_mutex_destroy(&sampler->mutex);
        free(sampler);
        return GPUTOP_ERROR_BACKEND;
    }

    pthread_condattr_destroy(&attributes);

    for (i = 0; i < GPUTOP_MAX_DEVICES; i++) {
        if (gputop_history_init(&sampler->histories[i],
                                history_capacity) != GPUTOP_OK) {
            gputop_sampler_destroy(sampler);
            return GPUTOP_ERROR_MEMORY;
        }
    }

    *output = sampler;

    return GPUTOP_OK;
}

GpuTopError gputop_sampler_start(GpuSampler *sampler)
{
    if (sampler == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    if (sampler->started) {
        return GPUTOP_OK;
    }

    atomic_store(&sampler->stop_requested, false);

    if (pthread_create(&sampler->thread, NULL,
                       sampler_thread, sampler) != 0) {
        return GPUTOP_ERROR_BACKEND;
    }

    sampler->started = true;

    return GPUTOP_OK;
}

GpuTopError gputop_sampler_stop(GpuSampler *sampler)
{
    if (sampler == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    atomic_store(&sampler->stop_requested, true);

    pthread_mutex_lock(&sampler->mutex);
    pthread_cond_broadcast(&sampler->condition);
    pthread_mutex_unlock(&sampler->mutex);

    if (sampler->started) {
        pthread_join(sampler->thread, NULL);
        sampler->started = false;
    }

    return GPUTOP_OK;
}

void gputop_sampler_destroy(GpuSampler *sampler)
{
    size_t i;

    if (sampler == NULL) {
        return;
    }

    (void)gputop_sampler_stop(sampler);

    for (i = 0; i < GPUTOP_MAX_DEVICES; i++) {
        gputop_history_destroy(&sampler->histories[i]);
    }

    pthread_cond_destroy(&sampler->condition);
    pthread_mutex_destroy(&sampler->mutex);
    free(sampler);
}

GpuTopError gputop_sampler_snapshot_copy(
    GpuSampler *sampler,
    GpuSnapshot *output)
{
    if (sampler == NULL || output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&sampler->mutex);
    *output = sampler->current;
    pthread_mutex_unlock(&sampler->mutex);

    return GPUTOP_OK;
}

GpuTopError gputop_sampler_history_snapshot(
    GpuSampler *sampler,
    size_t device_slot,
    GpuTelemetry *output,
    size_t capacity,
    size_t *count)
{
    GpuHistory *history;
    size_t total;
    size_t start;
    size_t copied = 0;
    size_t i;

    if (sampler == NULL || output == NULL || count == NULL ||
        device_slot >= GPUTOP_MAX_DEVICES) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&sampler->mutex);

    history = &sampler->histories[device_slot];
    total = history->count;

    /* keep newest sample when caller buffer is smaller than history */
    start = total > capacity ? total - capacity : 0;

    for (i = start; i < total; i++) {
        if (gputop_history_get(history, i, &output[copied]) == GPUTOP_OK) {
            copied++;
        }
    }

    pthread_mutex_unlock(&sampler->mutex);

    *count = copied;

    return GPUTOP_OK;
}
