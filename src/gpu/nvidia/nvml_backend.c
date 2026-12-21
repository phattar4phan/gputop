#include "header/gpu.h"
#include "header/time.h"

#include <nvml.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    bool initialized;
    nvmlDevice_t handles[GPUTOP_MAX_DEVICES];
} NvidiaContext;

static GpuTopError map_nvml_error(
    nvmlReturn_t result,
    const char *operation)
{
    if (result == NVML_SUCCESS) {
        return GPUTOP_OK;
    }

    if (result == NVML_ERROR_NOT_SUPPORTED) {
        return GPUTOP_ERROR_UNSUPPORTED;
    }

    if (result == NVML_ERROR_UNINITIALIZED) {
        return GPUTOP_ERROR_NOT_INITIALIZED;
    }

    if (result == NVML_ERROR_GPU_IS_LOST) {
        return GPUTOP_ERROR_DEVICE_LOST;
    }

    if (result == NVML_ERROR_NOT_FOUND ||
        result == NVML_ERROR_GPU_NOT_FOUND) {
        return GPUTOP_ERROR_DEVICE_NOT_FOUND;
    }

    if (result == NVML_ERROR_NO_PERMISSION) {
        return GPUTOP_ERROR_PERMISSION;
    }

    if (result == NVML_ERROR_DRIVER_NOT_LOADED) {
        return GPUTOP_ERROR_BACKEND_UNAVAILABLE;
    }

    if (result == NVML_ERROR_INVALID_ARGUMENT) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    fprintf(stderr, "gputop: %s failed: %s\n",
            operation,
            nvmlErrorString(result));

    return GPUTOP_ERROR_BACKEND;
}

static NvidiaContext *checked(
    GpuBackend *backend,
    GpuTopError *error)
{
    NvidiaContext *context;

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

static nvmlDevice_t handle_of(
    const GpuDevice *device,
    const NvidiaContext *context)
{
    if (device->index >= GPUTOP_MAX_DEVICES) {
        return NULL;
    }

    return context->handles[device->index];
}

static GpuTopError nvidia_initialize(GpuBackend *backend)
{
    NvidiaContext *context;
    nvmlReturn_t result;

    if (backend == NULL || backend->context == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = backend->context;

    if (context->initialized) {
        return GPUTOP_OK;
    }

    result = nvmlInit();

    if (result != NVML_SUCCESS) {
        return map_nvml_error(result, "nvmlInit");
    }

    context->initialized = true;

    return GPUTOP_OK;
}

static GpuTopError nvidia_discover(
    GpuBackend *backend,
    GpuDevice *devices,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    NvidiaContext *context;

    unsigned int gpu_count = 0;
    unsigned int i;

    nvmlReturn_t result;

    if (devices == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    *count = 0;

    result = nvmlDeviceGetCount(&gpu_count);

    if (result != NVML_SUCCESS) {
        return map_nvml_error(result, "nvmlDeviceGetCount");
    }

    for (i = 0;
         i < gpu_count && (size_t)i < capacity &&
         (size_t)i < GPUTOP_MAX_DEVICES;
         i++) {
        GpuDevice *device = &devices[i];
        nvmlPciInfo_t pci_info;

        memset(device, 0, sizeof(*device));

        result = nvmlDeviceGetHandleByIndex(i, &context->handles[i]);

        if (result != NVML_SUCCESS) {
            return map_nvml_error(result,
                                  "nvmlDeviceGetHandleByIndex");
        }

        result = nvmlDeviceGetUUID(
            context->handles[i],
            device->uuid,
            (unsigned int)sizeof(device->uuid)
        );

        if (result != NVML_SUCCESS) {
            return map_nvml_error(result, "nvmlDeviceGetUUID");
        }

        result = nvmlDeviceGetName(
            context->handles[i],
            device->name,
            (unsigned int)sizeof(device->name)
        );

        if (result != NVML_SUCCESS) {
            return map_nvml_error(result, "nvmlDeviceGetName");
        }

        device->vendor = GPU_VENDOR_NVIDIA;
        device->index = i;

        memset(&pci_info, 0, sizeof(pci_info));

        if (nvmlDeviceGetPciInfo(context->handles[i],
                                 &pci_info) == NVML_SUCCESS) {
            snprintf(device->pci_address,
                     sizeof(device->pci_address),
                     "%.*s",
                     (int)sizeof(device->pci_address) - 1,
                     pci_info.busId);
        }

        (*count)++;
    }

    return GPUTOP_OK;
}

static GpuTopError nvidia_get_capabilities(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuCapabilities *capabilities)
{
    GpuTopError error;

    if (device == NULL || capabilities == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    if (checked(backend, &error) == NULL) {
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

    /* Laptop GPUs may still report fan speed as not-available. */
    return GPUTOP_OK;
}

static GpuTopError nvidia_read_telemetry(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTelemetry *output)
{
    GpuTopError error;
    NvidiaContext *context;
    nvmlDevice_t handle;

    nvmlUtilization_t utilization;
    nvmlMemory_t memory;

    unsigned int value;

    if (device == NULL || output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    handle = handle_of(device, context);

    if (handle == NULL) {
        return GPUTOP_ERROR_DEVICE_NOT_FOUND;
    }

    /* Zeroed values stay invalid unless a read below sets its flag. */
    memset(output, 0, sizeof(*output));

    memset(&utilization, 0, sizeof(utilization));

    if (nvmlDeviceGetUtilizationRates(handle,
                                      &utilization) == NVML_SUCCESS) {
        output->utilization_percent = utilization.gpu;
        output->utilization_valid = true;
    }

    if (nvmlDeviceGetTemperature(handle,
                                 NVML_TEMPERATURE_GPU,
                                 &value) == NVML_SUCCESS) {
        output->temperature_celsius = (double)value;
        output->temperature_valid = true;
    }

    /* NVML power usage is already milliwatts, matching the model. */
    if (nvmlDeviceGetPowerUsage(handle, &value) == NVML_SUCCESS) {
        output->power_mw = value;
        output->power_valid = true;
    }

    if (nvmlDeviceGetClockInfo(handle, NVML_CLOCK_SM,
                               &value) == NVML_SUCCESS) {
        output->core_clock_mhz = value;
        output->core_clock_valid = true;
    }

    if (nvmlDeviceGetClockInfo(handle, NVML_CLOCK_MEM,
                               &value) == NVML_SUCCESS) {
        output->memory_clock_mhz = value;
        output->memory_clock_valid = true;
    }

    if (nvmlDeviceGetFanSpeed(handle, &value) == NVML_SUCCESS &&
        value <= 100) {
        output->fan_percent = value;
        output->fan_valid = true;
    }

    memset(&memory, 0, sizeof(memory));

    if (nvmlDeviceGetMemoryInfo(handle, &memory) == NVML_SUCCESS) {
        output->memory.used_bytes = (uint64_t)memory.used;
        output->memory.total_bytes = (uint64_t)memory.total;
        output->memory.valid = true;
    }

    output->timestamp_ns = gputop_now_ns();

    return GPUTOP_OK;
}

static GpuTopError nvidia_read_processes(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuProcessInfo *processes,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    NvidiaContext *context;
    nvmlDevice_t handle;

    nvmlProcessInfo_t nvml_processes[GPUTOP_MAX_PROCESSES];

    unsigned int process_count = 0;
    unsigned int requested;
    unsigned int i;

    nvmlReturn_t result;

    if (device == NULL || processes == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    handle = handle_of(device, context);

    if (handle == NULL) {
        return GPUTOP_ERROR_DEVICE_NOT_FOUND;
    }

    *count = 0;

    /* Fetch at full array capacity: a separate size query races new procs. */
    requested = GPUTOP_MAX_PROCESSES;

    if ((size_t)requested > capacity) {
        requested = (unsigned int)capacity;
    }

    (void)process_count;

    result = nvmlDeviceGetComputeRunningProcesses(
        handle,
        &requested,
        nvml_processes
    );

    if (result == NVML_ERROR_INSUFFICIENT_SIZE) {
        /* Process list grew between query and fetch; retry once. */
        if (requested > GPUTOP_MAX_PROCESSES) {
            requested = GPUTOP_MAX_PROCESSES;
        }

        if ((size_t)requested > capacity) {
            requested = (unsigned int)capacity;
        }

        result = nvmlDeviceGetComputeRunningProcesses(
            handle,
            &requested,
            nvml_processes
        );
    }

    if (result != NVML_SUCCESS) {
        return map_nvml_error(
            result,
            "nvmlDeviceGetComputeRunningProcesses"
        );
    }

    for (i = 0; i < requested; i++) {
        processes[i].pid = nvml_processes[i].pid;
        processes[i].used_bytes =
            (uint64_t)nvml_processes[i].usedGpuMemory;

        /* Driver uses all-ones as sentinel, not a real byte count. */
        processes[i].used_bytes_valid =
            nvml_processes[i].usedGpuMemory !=
            (unsigned long long)-1;
    }

    *count = requested;

    return GPUTOP_OK;
}

static void nvidia_shutdown(GpuBackend *backend)
{
    NvidiaContext *context;

    if (backend == NULL || backend->context == NULL) {
        return;
    }

    context = backend->context;

    if (context->initialized) {
        (void)nvmlShutdown();
        context->initialized = false;
    }

    free(context);
    backend->context = NULL;
    backend->ops = NULL;
}

static const GpuBackendOps nvidia_ops = {
    .initialize = nvidia_initialize,
    .discover = nvidia_discover,
    .get_capabilities = nvidia_get_capabilities,
    .read_telemetry = nvidia_read_telemetry,
    .read_processes = nvidia_read_processes,
    .shutdown = nvidia_shutdown
};

GpuTopError gputop_nvidia_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options)
{
    NvidiaContext *context;

    (void)options;

    if (backend == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = calloc(1, sizeof(*context));

    if (context == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    backend->ops = &nvidia_ops;
    backend->context = context;

    return GPUTOP_OK;
}
