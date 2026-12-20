#ifndef GPUTOP_TELEMETRY_H
#define GPUTOP_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t used_bytes;
    uint64_t total_bytes;
    bool valid;
} GpuMemory;

typedef struct {
    uint32_t utilization_percent;
    bool utilization_valid;

    double temperature_celsius;
    bool temperature_valid;

    uint32_t power_mw;
    bool power_valid;

    uint32_t fan_percent;
    bool fan_valid;

    uint32_t fan_rpm;
    bool fan_rpm_valid;

    uint32_t core_clock_mhz;
    bool core_clock_valid;

    uint32_t memory_clock_mhz;
    bool memory_clock_valid;

    GpuMemory memory;

    uint64_t timestamp_ns;
} GpuTelemetry;

#endif