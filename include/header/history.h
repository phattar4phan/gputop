#ifndef GPUTOP_HISTORY_H
#define GPUTOP_HISTORY_H

#include <stddef.h>

#include "error.h"
#include "telemetry.h"

typedef struct {
    GpuTelemetry *samples;
    size_t capacity;
    size_t head;
    size_t count;
} GpuHistory;

GpuTopError gputop_history_init(
    GpuHistory *history,
    size_t capacity
);

void gputop_history_destroy(GpuHistory *history);

GpuTopError gputop_history_push(
    GpuHistory *history,
    const GpuTelemetry *sample
);

GpuTopError gputop_history_get(
    const GpuHistory *history,
    size_t index_from_oldest,
    GpuTelemetry *output
);

#endif
