#include "headers/gpu.h"
#include "headers/time.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    bool initialized;
    GpuMockFault fault;
    uint32_t telemetry_reads;
} MockContext;

static MockContext *checked(GpuBackend *backend, GpuTopError *error)
{
    MockContext *context;

    if (backend == NULL || backend->context == NULL) {
        *error = GPUTOP_ERROR_INVALID_ARGUMENT;
        return NULL;
    }

    context = backend->context;

    if (!context->initialized) {
        *error = GPUTOP_ERROR_NOT_INITIALIZED;
        return NULL;
    }

    *error = GPUTOP_OK;
    return context;
}

static GpuTopError mock_initialize(GpuBackend *backend)
{
    MockContext *context;

    if (backend == NULL || backend->context == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = backend->context;

    if (context->fault == GPU_MOCK_FAIL_INIT) {
        return GPUTOP_ERROR_BACKEND_UNAVAILABLE;
    }

    context->initialized = true;

    return GPUTOP_OK;
}

static GpuTopError mock_discover(
    GpuBackend *backend,
    GpuDevice *devices,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    MockContext *context;

    if (devices == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    *count = 0;

    if (capacity == 0) {
        return GPUTOP_OK;
    }

    if (context->fault == GPU_MOCK_VANISH &&
        context->telemetry_reads > 0) {
        return GPUTOP_OK;
    }

    memset(&devices[0], 0, sizeof(devices[0]));
    strcpy(devices[0].uuid, "mock-gpu-0");
    strcpy(devices[0].name, "Mock GPU");
    strcpy(devices[0].pci_address, "0000:00:00.0");
    devices[0].vendor = GPU_VENDOR_UNKNOWN;
    devices[0].index = 0;
    *count = 1;

    return GPUTOP_OK;
}

static GpuTopError mock_get_capabilities(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuCapabilities *capabilities)
{
    GpuTopError error;
    MockContext *context;

    if (device == NULL || capabilities == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    memset(capabilities, 0, sizeof(*capabilities));
    capabilities->utilization = true;
    capabilities->temperature = true;
    capabilities->power = true;
    capabilities->core_clock = true;
    capabilities->memory_clock = true;
    capabilities->memory = true;
    capabilities->processes = true;

    // mirrors local gpu
    return GPUTOP_OK;
}

static GpuTopError mock_read_telemetry(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTelemetry *output)
{
    GpuTopError error;
    MockContext *context;

    if (device == NULL || output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    if (context->fault == GPU_MOCK_VANISH &&
        context->telemetry_reads > 0) {
        return GPUTOP_ERROR_DEVICE_LOST;
    }

    context->telemetry_reads++;

    memset(output, 0, sizeof(*output));

    output->utilization_percent = 42;
    output->utilization_valid = true;

    if (context->fault == GPU_MOCK_PARTIAL) {
        output->timestamp_ns = gputop_now_ns();
        return GPUTOP_OK;
    }

    output->temperature_celsius = 55.5;
    output->temperature_valid = true;

    output->power_mw = 123000;
    output->power_valid = true;

    output->core_clock_mhz = 1800;
    output->core_clock_valid = true;

    output->memory_clock_mhz = 7000;
    output->memory_clock_valid = true;

    output->memory.used_bytes = 1024ULL * 1024ULL * 1024ULL;
    output->memory.total_bytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;
    output->memory.valid = true;

    output->timestamp_ns = gputop_now_ns();

    return GPUTOP_OK;
}

static GpuTopError mock_read_processes(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuProcessInfo *processes,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    MockContext *context;

    if (device == NULL || processes == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    *count = 0;

    if (capacity == 0) {
        return GPUTOP_OK;
    }

    processes[0].pid = 4242;
    processes[0].used_bytes = 256ULL * 1024ULL * 1024ULL;
    processes[0].used_bytes_valid = true;
    *count = 1;

    return GPUTOP_OK;
}

static void mock_shutdown(GpuBackend *backend)
{
    if (backend == NULL) {
        return;
    }

    free(backend->context);
    backend->context = NULL;
    backend->ops = NULL;
}

static const GpuBackendOps mock_ops = {
    .initialize = mock_initialize,
    .discover = mock_discover,
    .get_capabilities = mock_get_capabilities,
    .read_telemetry = mock_read_telemetry,
    .read_processes = mock_read_processes,
    .shutdown = mock_shutdown
};

GpuTopError gputop_mock_backend_create_ex(
    GpuBackend *backend,
    const GpuBackendOptions *options,
    GpuMockFault fault)
{
    MockContext *context;

    (void)options;

    if (backend == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = calloc(1, sizeof(*context));

    if (context == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    context->fault = fault;
    backend->ops = &mock_ops;
    backend->context = context;

    return GPUTOP_OK;
}

GpuTopError gputop_mock_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options)
{
    return gputop_mock_backend_create_ex(backend, options, GPU_MOCK_OK);
}