#ifndef GPUTOP_CONFIG_H
#define GPUTOP_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#include "error.h"

typedef struct {
    char backend[16];
    uint32_t sample_interval_ms;
    size_t history_capacity;
} GputopConfig;

void gputop_config_defaults(GputopConfig *config);

GpuTopError gputop_config_load_file(
    const char *path,
    GputopConfig *config
);

GpuTopError gputop_config_load_default(GputopConfig *config);

#endif
