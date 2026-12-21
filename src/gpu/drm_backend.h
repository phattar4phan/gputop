#ifndef GPUTOP_DRM_BACKEND_H
#define GPUTOP_DRM_BACKEND_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>

#include "header/error.h"
#include "header/gpu.h"
#include "header/telemetry.h"

typedef enum {
    GPUTOP_DRM_AMD,
    GPUTOP_DRM_INTEL
} GputopDrmVendor;

typedef struct {
    char card_dir[PATH_MAX];
    char device_dir[PATH_MAX];
    char hwmon_dir[PATH_MAX];
    char pci_address[16];

    bool has_hwmon;

    uint64_t last_energy_uj;
    uint64_t last_energy_ns;
    bool energy_valid;

    uint64_t last_busy;
    uint64_t last_total;
    uint64_t last_delta_ns;
    bool fdinfo_valid;
} GputopDrmSlot;

typedef struct {
    bool initialized;
    GputopDrmVendor vendor;
    const char *sysfs_root;
    const char *proc_root;
    GputopDrmSlot slots[GPUTOP_MAX_DEVICES];
} GputopDrmContext;

bool gputop_drm_client_matches(
    const GputopDrmSlot *slot,
    GputopDrmVendor vendor,
    const char *client_pdev,
    const char *client_driver
);

GpuTopError gputop_drm_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options,
    GputopDrmVendor vendor
);

GpuTopError gputop_intel_read_telemetry(
    GputopDrmSlot *slot,
    const char *proc_root,
    GpuTelemetry *output
);

const GputopDrmSlot *gputop_drm_get_slot(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTopError *error
);

#endif
