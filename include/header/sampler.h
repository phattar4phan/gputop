#ifndef GPUTOP_SAMPLER_H
#define GPUTOP_SAMPLER_H

#include <stddef.h>
#include <stdint.h>

#include "error.h"
#include "gpu.h"
#include "telemetry.h"

typedef enum {
    GPU_DEVICE_READY,
    GPU_DEVICE_DEGRADED,
    GPU_DEVICE_LOST
} GpuDeviceState;

typedef struct {
    GpuDevice devices[GPUTOP_MAX_DEVICES];
    GpuTelemetry telemetry[GPUTOP_MAX_DEVICES];
    GpuProcessInfo processes[GPUTOP_MAX_DEVICES][GPUTOP_MAX_PROCESSES];
    size_t process_counts[GPUTOP_MAX_DEVICES];
    GpuDeviceState states[GPUTOP_MAX_DEVICES];
    size_t device_count;
    uint64_t sequence;
} GpuSnapshot;

typedef struct GpuSampler GpuSampler;

GpuTopError gputop_sampler_create(
    GpuBackend *backend,
    uint32_t interval_ms,
    size_t history_capacity,
    GpuSampler **output
);

GpuTopError gputop_sampler_start(GpuSampler *sampler);

GpuTopError gputop_sampler_stop(GpuSampler *sampler);

void gputop_sampler_destroy(GpuSampler *sampler);

GpuTopError gputop_sampler_snapshot_copy(
    GpuSampler *sampler,
    GpuSnapshot *output
);

GpuTopError gputop_sampler_history_snapshot(
    GpuSampler *sampler,
    size_t device_slot,
    GpuTelemetry *output,
    size_t capacity,
    size_t *count
);

#endif
