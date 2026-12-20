#include "header/error.h"
#include "header/gpu.h"
#include "header/logger.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>

static const char *vendor_name(GpuVendor vendor)
{
    switch (vendor) {
    case GPU_VENDOR_NVIDIA:
        return "nvidia";
    case GPU_VENDOR_AMD:
        return "amd";
    case GPU_VENDOR_INTEL:
        return "intel";
    case GPU_VENDOR_UNKNOWN:
    default:
        return "unknown";
    }
}

static void print_telemetry(const GpuTelemetry *telemetry)
{
    if (telemetry->utilization_valid) {
        printf("  util: %" PRIu32 "%%\n",
               telemetry->utilization_percent);
    } else {
        printf("  util: N/A\n");
    }

    if (telemetry->temperature_valid) {
        printf("  temp: %.1f C\n", telemetry->temperature_celsius);
    } else {
        printf("  temp: N/A\n");
    }

    if (telemetry->power_valid) {
        printf("  power: %" PRIu32 " mW\n", telemetry->power_mw);
    } else {
        printf("  power: N/A\n");
    }

    if (telemetry->fan_valid) {
        printf("  fan: %" PRIu32 "%%\n", telemetry->fan_percent);
    } else if (telemetry->fan_rpm_valid) {
        printf("  fan: %" PRIu32 " RPM\n", telemetry->fan_rpm);
    } else {
        printf("  fan: N/A\n");
    }

    if (telemetry->core_clock_valid) {
        printf("  core clock: %" PRIu32 " MHz\n",
               telemetry->core_clock_mhz);
    } else {
        printf("  core clock: N/A\n");
    }

    if (telemetry->memory_clock_valid) {
        printf("  mem clock: %" PRIu32 " MHz\n",
               telemetry->memory_clock_mhz);
    } else {
        printf("  mem clock: N/A\n");
    }

    if (telemetry->memory.valid) {
        printf("  memory: %" PRIu64 "/%" PRIu64 " bytes\n",
               telemetry->memory.used_bytes,
               telemetry->memory.total_bytes);
    } else {
        printf("  memory: N/A\n");
    }
}

// mock only for fallback, for amd/intel because it isnt tested yet
static GpuTopError create_default_backend(
    GpuBackend *backend,
    bool *used_mock)
{
    GpuTopError error;

    *used_mock = true;

#if defined(GPUTOP_HAS_NVIDIA)
    {
        GpuDevice probe[GPUTOP_MAX_DEVICES];
        size_t probe_count = 0;

        if (gputop_nvidia_backend_create(backend, NULL) == GPUTOP_OK) {
            error = backend->ops->initialize(backend);

            if (error == GPUTOP_OK) {
                error = backend->ops->discover(
                    backend,
                    probe,
                    GPUTOP_MAX_DEVICES,
                    &probe_count
                );
            }

            if (error == GPUTOP_OK && probe_count > 0) {
                *used_mock = false;
                return GPUTOP_OK;
            }

            backend->ops->shutdown(backend);
        }
    }
#endif

    error = gputop_mock_backend_create(backend, NULL);

    if (error != GPUTOP_OK) {
        return error;
    }

    return backend->ops->initialize(backend);
}

int main(int argc, char *argv[])
{
    GpuBackend backend = {0};
    GpuDevice devices[GPUTOP_MAX_DEVICES];
    GpuProcessInfo processes[GPUTOP_MAX_PROCESSES];

    size_t device_count = 0;
    size_t process_count = 0;
    size_t i;

    bool used_mock = false;
    GpuTopError error;

    (void)argv;

    if (argc > 1) {
        fprintf(stderr, "usage: gputop\n");
        return 1;
    }

    error = create_default_backend(&backend, &used_mock);

    if (error != GPUTOP_OK) {
        gputop_log_error("%s", gputop_strerror(error));
        return 1;
    }

    if (used_mock) {
        fprintf(stderr, "gputop: no NVIDIA GPU found, using mock\n");
    }

    error = backend.ops->discover(
        &backend,
        devices,
        GPUTOP_MAX_DEVICES,
        &device_count
    );

    if (error != GPUTOP_OK) {
        gputop_log_error("discover: %s", gputop_strerror(error));
        backend.ops->shutdown(&backend);
        return 1;
    }

    if (device_count == 0) {
        printf("no GPU found\n");
    }

    for (i = 0; i < device_count; i++) {
        GpuTelemetry telemetry;
        size_t j;

        printf("[%" PRIu32 "] %s (%s) %s\n",
               devices[i].index,
               devices[i].name,
               vendor_name(devices[i].vendor),
               devices[i].uuid);

        error = backend.ops->read_telemetry(
            &backend,
            &devices[i],
            &telemetry
        );

        if (error == GPUTOP_OK) {
            print_telemetry(&telemetry);
        } else {
            gputop_log_error("read_telemetry[%zu]: %s",
                             i,
                             gputop_strerror(error));
        }

        error = backend.ops->read_processes(
            &backend,
            &devices[i],
            processes,
            GPUTOP_MAX_PROCESSES,
            &process_count
        );

        if (error == GPUTOP_OK) {
            for (j = 0; j < process_count; j++) {
                if (processes[j].used_bytes_valid) {
                    printf("  pid %" PRIu32 ": %" PRIu64 " bytes\n",
                           processes[j].pid,
                           processes[j].used_bytes);
                } else {
                    printf("  pid %" PRIu32 ": N/A\n",
                           processes[j].pid);
                }
            }
        } else {
            gputop_log_error("read_processes[%zu]: %s",
                             i,
                             gputop_strerror(error));
        }
    }

    backend.ops->shutdown(&backend);

    return 0;
}