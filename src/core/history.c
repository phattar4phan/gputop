#include "header/history.h"

#include <stdlib.h>
#include <string.h>

GpuTopError gputop_history_init(GpuHistory *history, size_t capacity)
{
    if (history == NULL || capacity == 0) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    memset(history, 0, sizeof(*history));

    history->samples = calloc(capacity, sizeof(*history->samples));

    if (history->samples == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    history->capacity = capacity;

    return GPUTOP_OK;
}

void gputop_history_destroy(GpuHistory *history)
{
    if (history == NULL) {
        return;
    }

    free(history->samples);
    memset(history, 0, sizeof(*history));
}

GpuTopError gputop_history_push(
    GpuHistory *history,
    const GpuTelemetry *sample)
{
    if (history == NULL || history->samples == NULL || sample == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    history->samples[history->head] = *sample;
    history->head = (history->head + 1) % history->capacity;

    if (history->count < history->capacity) {
        history->count++;
    }

    return GPUTOP_OK;
}

GpuTopError gputop_history_get(
    const GpuHistory *history,
    size_t index_from_oldest,
    GpuTelemetry *output)
{
    size_t oldest;

    if (history == NULL || history->samples == NULL || output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    if (index_from_oldest >= history->count) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    oldest = (history->head + history->capacity - history->count) %
             history->capacity;

    *output = history->samples[
        (oldest + index_from_oldest) % history->capacity];

    return GPUTOP_OK;
}
