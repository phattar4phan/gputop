#ifndef GPUTOP_SYSFS_UTIL_H
#define GPUTOP_SYSFS_UTIL_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#include "header/error.h"
#include "header/gpu.h"

typedef struct {
    uint32_t pid;
    uint32_t client_id;
    char pdev[16];
    char driver[16];

    uint64_t engine_ns;

    uint64_t cycles_busy;
    uint64_t cycles_total;
    bool has_cycles;

    uint64_t local_bytes;
    bool has_local;
} GputopFdinfoClient;

GpuTopError gputop_sysfs_read_u64_file(
    const char *path,
    uint64_t *output
);

GpuTopError gputop_sysfs_read_text_file(
    const char *path,
    char *output,
    size_t capacity
);

GpuTopError gputop_sysfs_first_u64(
    const char *base_directory,
    const char *const *relative_paths,
    size_t relative_count,
    uint64_t *output
);

GpuTopError gputop_sysfs_find_hwmon(
    const char *device_directory,
    char *output,
    size_t capacity
);

GpuTopError gputop_sysfs_find_by_name(
    const char *base_directory,
    const char *file_name,
    int max_depth,
    char *output,
    size_t capacity
);

GpuTopError gputop_sysfs_scan_cards(
    const char *sysfs_root,
    uint32_t pci_vendor_id,
    GpuVendor vendor,
    const char *name_prefix,
    GpuDevice *devices,
    size_t capacity,
    size_t *count,
    char card_paths[][PATH_MAX],
    char device_paths[][PATH_MAX]
);

GpuTopError gputop_sysfs_read_fdinfo_clients(
    const char *proc_root,
    GputopFdinfoClient *clients,
    size_t capacity,
    size_t *count
);

#endif
