#include "header/config.h"
#include "header/dashboard.h"
#include "header/error.h"
#include "header/gpu.h"
#include "header/logger.h"
#include "header/sampler.h"

#include <inttypes.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested = 0;

static void handle_signal(int signo)
{
    (void)signo;
    stop_requested = 1;
}

static GpuTopError create_named_backend(
    const char *name,
    GpuBackend *backend,
    const GpuBackendOptions *options)
{
    if (strcmp(name, "mock") == 0) {
        return gputop_mock_backend_create(backend, options);
    }

#if defined(GPUTOP_HAS_NVIDIA)
    if (strcmp(name, "nvidia") == 0) {
        return gputop_nvidia_backend_create(backend, options);
    }
#endif

    if (strcmp(name, "amd") == 0) {
        return gputop_amd_backend_create(backend, options);
    }

    if (strcmp(name, "intel") == 0) {
        return gputop_intel_backend_create(backend, options);
    }

    return GPUTOP_ERROR_INVALID_ARGUMENT;
}

static GpuTopError try_backend(
    const char *name,
    const GpuBackendOptions *options,
    bool *has_device)
{
    GpuBackend backend = {0};
    GpuDevice devices[GPUTOP_MAX_DEVICES];

    size_t device_count = 0;
    GpuTopError error;

    *has_device = false;

    error = create_named_backend(name, &backend, options);

    if (error != GPUTOP_OK) {
        return error;
    }

    error = backend.ops->initialize(&backend);

    if (error != GPUTOP_OK) {
        backend.ops->shutdown(&backend);
        return error;
    }

    error = backend.ops->discover(
        &backend,
        devices,
        GPUTOP_MAX_DEVICES,
        &device_count
    );

    backend.ops->shutdown(&backend);

    if (error != GPUTOP_OK) {
        return error;
    }

    *has_device = device_count > 0;

    return GPUTOP_OK;
}

/* mock on fallback */
static GpuTopError create_selected_backend(
    const char *requested,
    GpuBackend *backend,
    const GpuBackendOptions *options,
    bool *used_mock)
{
    static const char *const auto_names[] = {
        "nvidia",
        "amd",
        "intel"
    };

    size_t i;

    *used_mock = false;

    if (strcmp(requested, "auto") != 0) {
        *used_mock = strcmp(requested, "mock") == 0;
        return create_named_backend(requested, backend, options);
    }

    for (i = 0; i < sizeof(auto_names) / sizeof(auto_names[0]); i++) {
        bool has_device = false;

        if (try_backend(auto_names[i], options, &has_device) ==
                GPUTOP_OK &&
            has_device) {
            return create_named_backend(auto_names[i],
                                        backend, options);
        }
    }

    *used_mock = true;
    return gputop_mock_backend_create(backend, options);
}

static const char *state_name(GpuDeviceState state)
{
    switch (state) {
    case GPU_DEVICE_READY:
        return "READY";
    case GPU_DEVICE_DEGRADED:
        return "DEGRADED";
    case GPU_DEVICE_LOST:
        return "LOST";
    }

    return "?";
}

static void print_snapshot_line(
    const GpuDevice *device,
    GpuDeviceState state,
    const GpuTelemetry *telemetry)
{
    char utilization[24];
    char temperature[24];
    char power[24];
    char memory[64];

    if (telemetry->utilization_valid) {
        snprintf(utilization, sizeof(utilization), "%" PRIu32 "%%",
                 telemetry->utilization_percent);
    } else {
        strcpy(utilization, "N/A");
    }

    if (telemetry->temperature_valid) {
        snprintf(temperature, sizeof(temperature), "%.1fC",
                 telemetry->temperature_celsius);
    } else {
        strcpy(temperature, "N/A");
    }

    if (telemetry->power_valid) {
        snprintf(power, sizeof(power), "%" PRIu32 "mW",
                 telemetry->power_mw);
    } else {
        strcpy(power, "N/A");
    }

    if (telemetry->memory.valid) {
        snprintf(memory, sizeof(memory), "%" PRIu64 "/%" PRIu64,
                 telemetry->memory.used_bytes,
                 telemetry->memory.total_bytes);
    } else {
        strcpy(memory, "N/A");
    }

    printf("%s [%s] util=%s temp=%s power=%s mem=%s\n",
           device->name,
           state_name(state),
           utilization,
           temperature,
           power,
           memory);
}

/* piped output has no terminal to draw on, print per line instead */
static int run_headless(GpuSampler *sampler)
{
    GpuSnapshot snapshot;

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    while (!stop_requested) {
        struct timespec delay = {0, 200000000L};
        size_t i;

        nanosleep(&delay, NULL);

        if (gputop_sampler_snapshot_copy(sampler, &snapshot) != GPUTOP_OK) {
            continue;
        }

        if (snapshot.device_count == 0) {
            printf("no GPU found\n");
        } else {
            for (i = 0; i < snapshot.device_count; i++) {
                print_snapshot_line(
                    &snapshot.devices[i],
                    snapshot.states[i],
                    &snapshot.telemetry[i]
                );
            }
        }

        fflush(stdout);
    }

    return 0;
}

int main(int argc, char *argv[])
{
    GputopConfig config;
    GpuBackend backend = {0};
    GpuSampler *sampler = NULL;
    GpuBackendOptions options;

    bool used_mock = false;
    GpuTopError error;
    int result;

    (void)argv;

    if (argc > 1) {
        fprintf(stderr, "usage: gputop\n");
        return 1;
    }

    error = gputop_config_load_default(&config);

    if (error != GPUTOP_OK) {
        gputop_log_error("config: %s", gputop_strerror(error));
        return 1;
    }

    options.sysfs_root = getenv("GPUTOP_SYSFS_ROOT");
    options.proc_root = getenv("GPUTOP_PROC_ROOT");

    error = create_selected_backend(
        config.backend,
        &backend,
        &options,
        &used_mock
    );

    if (error != GPUTOP_OK) {
        gputop_log_error("backend '%s': %s",
                         config.backend,
                         gputop_strerror(error));
        return 1;
    }

    if (used_mock) {
        fprintf(stderr,
                "gputop: no GPU found, using mock\n");
    }

    error = backend.ops->initialize(&backend);

    if (error != GPUTOP_OK) {
        gputop_log_error("initialize: %s", gputop_strerror(error));
        backend.ops->shutdown(&backend);
        return 1;
    }

    error = gputop_sampler_create(
        &backend,
        config.sample_interval_ms,
        config.history_capacity,
        &sampler
    );

    if (error != GPUTOP_OK) {
        gputop_log_error("sampler: %s", gputop_strerror(error));
        backend.ops->shutdown(&backend);
        return 1;
    }

    error = gputop_sampler_start(sampler);

    if (error != GPUTOP_OK) {
        gputop_log_error("sampler start: %s", gputop_strerror(error));
        gputop_sampler_destroy(sampler);
        backend.ops->shutdown(&backend);
        return 1;
    }

    result = isatty(STDIN_FILENO)
        ? gputop_ui_run(sampler)
        : run_headless(sampler);

    gputop_sampler_stop(sampler);
    gputop_sampler_destroy(sampler);
    backend.ops->shutdown(&backend);

    return result;
}
