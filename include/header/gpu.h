#ifndef GPUTOP_GPU_H
#define GPUTOP_GPU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "error.h"
#include "telemetry.h"

#define GPUTOP_MAX_DEVICES 16
#define GPUTOP_MAX_PROCESSES 128

typedef enum {
    GPU_VENDOR_UNKNOWN,
    GPU_VENDOR_NVIDIA,
    GPU_VENDOR_AMD,
    GPU_VENDOR_INTEL
} GpuVendor;

typedef struct {
    char uuid[64];
    char name[128];
    char pci_address[16];

    GpuVendor vendor;
    uint32_t index;
} GpuDevice;

typedef struct {
    bool utilization;
    bool temperature;
    bool power;
    bool fan;
    bool core_clock;
    bool memory_clock;
    bool memory;
    bool processes;
} GpuCapabilities;

typedef struct {
    uint32_t pid;
    uint64_t used_bytes;
    bool used_bytes_valid;
} GpuProcessInfo;

typedef struct {
    const char *sysfs_root;
    const char *proc_root;
} GpuBackendOptions;

typedef struct GpuBackend GpuBackend;

typedef struct {
    GpuTopError (*initialize)(GpuBackend *backend);

    GpuTopError (*discover)(
        GpuBackend *backend,
        GpuDevice *devices,
        size_t capacity,
        size_t *count
    );

    GpuTopError (*get_capabilities)(
        GpuBackend *backend,
        const GpuDevice *device,
        GpuCapabilities *capabilities
    );

    GpuTopError (*read_telemetry)(
        GpuBackend *backend,
        const GpuDevice *device,
        GpuTelemetry *output
    );

    GpuTopError (*read_processes)(
        GpuBackend *backend,
        const GpuDevice *device,
        GpuProcessInfo *processes,
        size_t capacity,
        size_t *count
    );

    void (*shutdown)(GpuBackend *backend);
} GpuBackendOps;

struct GpuBackend {
    const GpuBackendOps *ops;
    void *context;
};

typedef enum {
    GPU_MOCK_OK,
    GPU_MOCK_FAIL_INIT,
    GPU_MOCK_PARTIAL,
    GPU_MOCK_VANISH
} GpuMockFault;

GpuTopError gputop_mock_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options
);

GpuTopError gputop_mock_backend_create_ex(
    GpuBackend *backend,
    const GpuBackendOptions *options,
    GpuMockFault fault
);

#if defined(GPUTOP_HAS_NVIDIA)
GpuTopError gputop_nvidia_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options
);
#endif

GpuTopError gputop_amd_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options
);

GpuTopError gputop_intel_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options
);

#endif