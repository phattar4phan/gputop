#include "drm_backend.h"

#include "header/time.h"
#include "sysfs_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *root_or_default(
    const char *value,
    const char *fallback)
{
    return (value != NULL && value[0] != '\0') ? value : fallback;
}

static GputopDrmContext *checked(
    GpuBackend *backend,
    GpuTopError *error)
{
    GputopDrmContext *context;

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

bool gputop_drm_client_matches(
    const GputopDrmSlot *slot,
    GputopDrmVendor vendor,
    const char *client_pdev,
    const char *client_driver)
{
    if (slot->pci_address[0] != '\0' &&
        client_pdev != NULL && client_pdev[0] != '\0') {
        return strcmp(slot->pci_address, client_pdev) == 0;
    }

    /* fallback to the drm driver name is no PCI identity */
    if (client_driver != NULL && client_driver[0] != '\0') {
        if (vendor == GPUTOP_DRM_AMD) {
            return strcmp(client_driver, "amdgpu") == 0;
        }

        return strcmp(client_driver, "i915") == 0 ||
               strcmp(client_driver, "xe") == 0;
    }

    return true;
}

const GputopDrmSlot *gputop_drm_get_slot(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTopError *error)
{
    GputopDrmContext *context = checked(backend, error);

    if (context == NULL) {
        return NULL;
    }

    if (device == NULL || device->index >= GPUTOP_MAX_DEVICES ||
        context->slots[device->index].card_dir[0] == '\0') {
        *error = GPUTOP_ERROR_DEVICE_NOT_FOUND;
        return NULL;
    }

    *error = GPUTOP_OK;
    return &context->slots[device->index];
}

static GpuTopError drm_initialize(GpuBackend *backend)
{
    GputopDrmContext *context;

    if (backend == NULL || backend->context == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = backend->context;
    context->initialized = true;

    return GPUTOP_OK;
}

static GpuTopError drm_discover(
    GpuBackend *backend,
    GpuDevice *devices,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    GputopDrmContext *context;

    char (*paths)[PATH_MAX];
    size_t i;

    if (devices == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = checked(backend, &error);

    if (context == NULL) {
        return error;
    }

    memset(context->slots, 0, sizeof(context->slots));

    paths = calloc((size_t)GPUTOP_MAX_DEVICES * 2, sizeof(*paths));

    if (paths == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    error = gputop_sysfs_scan_cards(
        context->sysfs_root,
        context->vendor == GPUTOP_DRM_AMD ? 0x1002u : 0x8086u,
        context->vendor == GPUTOP_DRM_AMD
            ? GPU_VENDOR_AMD
            : GPU_VENDOR_INTEL,
        context->vendor == GPUTOP_DRM_AMD ? "AMD" : "Intel",
        devices,
        capacity,
        count,
        paths,
        paths + GPUTOP_MAX_DEVICES
    );

    if (error != GPUTOP_OK) {
        free(paths);
        return error;
    }

    for (i = 0; i < *count; i++) {
        strcpy(context->slots[i].card_dir, paths[i]);
        strcpy(context->slots[i].device_dir,
               paths[GPUTOP_MAX_DEVICES + i]);
        strcpy(context->slots[i].pci_address,
               devices[i].pci_address);

        context->slots[i].has_hwmon =
            gputop_sysfs_find_hwmon(
                context->slots[i].device_dir,
                context->slots[i].hwmon_dir,
                sizeof(context->slots[i].hwmon_dir)
            ) == GPUTOP_OK;
    }

    free(paths);

    return GPUTOP_OK;
}

static GpuTopError parse_dpm_clock(
    const char *device_directory,
    const char *file_name,
    uint32_t *output_mhz)
{
    char path[PATH_MAX];
    char line[128];

    FILE *file;

    if (snprintf(path, sizeof(path), "%s/%s",
                 device_directory, file_name) >=
        (int)sizeof(path)) {
        return GPUTOP_ERROR_IO;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return GPUTOP_ERROR_IO;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        /* active level is marked with asterisk */
        if (strchr(line, '*') != NULL) {
            char *end = NULL;
            unsigned long value = strtoul(line, &end, 10);

            fclose(file);

            if (end == line) {
                return GPUTOP_ERROR_IO;
            }

            *output_mhz = (uint32_t)value;
            return GPUTOP_OK;
        }
    }

    fclose(file);

    return GPUTOP_ERROR_IO;
}

static GpuTopError amd_read_telemetry(
    const GputopDrmSlot *slot,
    GpuTelemetry *output)
{
    static const char *const utilization_paths[] = {
        "gpu_busy_percent"
    };

    static const char *const temperature_paths[] = {
        "temp1_input",
        "temp2_input",
        "temp3_input"
    };

    static const char *const power_paths[] = {
        "power1_average",
        "power1_input"
    };

    static const char *const fan_pwm_paths[] = {
        "pwm1"
    };

    static const char *const fan_rpm_paths[] = {
        "fan1_input"
    };

    static const char *const core_clock_paths[] = {
        "freq1_input"
    };

    static const char *const memory_clock_paths[] = {
        "freq2_input"
    };

    static const char *const memory_total_paths[] = {
        "mem_info_vram_total"
    };

    static const char *const memory_used_paths[] = {
        "mem_info_vram_used"
    };

    uint64_t value;
    uint64_t total = 0;
    uint64_t used = 0;

    bool has_total;
    bool has_used;

    memset(output, 0, sizeof(*output));

    if (gputop_sysfs_first_u64(slot->device_dir,
                               utilization_paths, 1,
                               &value) == GPUTOP_OK &&
        value <= 100) {
        output->utilization_percent = (uint32_t)value;
        output->utilization_valid = true;
    }

    if (slot->has_hwmon) {
        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   temperature_paths, 3,
                                   &value) == GPUTOP_OK &&
            value <= 200000) {
            output->temperature_celsius = (double)value / 1000.0;
            output->temperature_valid = true;
        }

        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   power_paths, 2,
                                   &value) == GPUTOP_OK &&
            value / 1000 <= 2000000) {
            output->power_mw = (uint32_t)(value / 1000);
            output->power_valid = true;
        }

        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   fan_pwm_paths, 1,
                                   &value) == GPUTOP_OK &&
            value <= 255) {
            output->fan_percent = (uint32_t)((value * 100) / 255);
            output->fan_valid = true;
        }

        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   fan_rpm_paths, 1,
                                   &value) == GPUTOP_OK &&
            value <= 100000) {
            output->fan_rpm = (uint32_t)value;
            output->fan_rpm_valid = true;
        }

        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   core_clock_paths, 1,
                                   &value) == GPUTOP_OK) {
            output->core_clock_mhz = (uint32_t)(value / 1000000);
            output->core_clock_valid = true;
        }

        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   memory_clock_paths, 1,
                                   &value) == GPUTOP_OK) {
            output->memory_clock_mhz = (uint32_t)(value / 1000000);
            output->memory_clock_valid = true;
        }
    }

    if (!output->core_clock_valid &&
        parse_dpm_clock(slot->device_dir, "pp_dpm_sclk",
                        &output->core_clock_mhz) == GPUTOP_OK) {
        output->core_clock_valid = true;
    }

    if (!output->memory_clock_valid &&
        parse_dpm_clock(slot->device_dir, "pp_dpm_mclk",
                        &output->memory_clock_mhz) == GPUTOP_OK) {
        output->memory_clock_valid = true;
    }

    has_total = gputop_sysfs_first_u64(slot->device_dir,
                                       memory_total_paths, 1,
                                       &total) == GPUTOP_OK;

    has_used = gputop_sysfs_first_u64(slot->device_dir,
                                      memory_used_paths, 1,
                                      &used) == GPUTOP_OK;

    if (has_total) {
        output->memory.total_bytes = total;
    }

    if (has_used) {
        output->memory.used_bytes = used;
    }

    output->memory.valid = has_total && has_used && used <= total;
    output->timestamp_ns = gputop_now_ns();

    return GPUTOP_OK;
}

static GpuTopError drm_get_capabilities(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuCapabilities *capabilities)
{
    GpuTopError error;
    const GputopDrmSlot *slot;

    GputopDrmContext *context;
    GpuTelemetry telemetry;

    if (capabilities == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    slot = gputop_drm_get_slot(backend, device, &error);

    if (slot == NULL) {
        return error;
    }

    context = backend->context;

    if (context->vendor == GPUTOP_DRM_AMD) {
        (void)amd_read_telemetry(slot, &telemetry);
    } else {
        (void)gputop_intel_read_telemetry(
            (GputopDrmSlot *)slot,
            context->proc_root,
            &telemetry
        );
    }

    memset(capabilities, 0, sizeof(*capabilities));
    capabilities->utilization = telemetry.utilization_valid;
    capabilities->temperature = telemetry.temperature_valid;
    capabilities->power = telemetry.power_valid;
    capabilities->fan =
        telemetry.fan_valid || telemetry.fan_rpm_valid;
    capabilities->core_clock = telemetry.core_clock_valid;
    capabilities->memory_clock = telemetry.memory_clock_valid;
    capabilities->memory = telemetry.memory.valid;
    capabilities->processes = true;

    return GPUTOP_OK;
}

static GpuTopError drm_read_telemetry(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTelemetry *output)
{
    GpuTopError error;
    const GputopDrmSlot *slot;

    GputopDrmContext *context;

    if (output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    slot = gputop_drm_get_slot(backend, device, &error);

    if (slot == NULL) {
        return error;
    }

    context = backend->context;

    if (context->vendor == GPUTOP_DRM_AMD) {
        return amd_read_telemetry(slot, output);
    }

    return gputop_intel_read_telemetry(
        (GputopDrmSlot *)slot,
        context->proc_root,
        output
    );
}

static GpuTopError drm_read_processes(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuProcessInfo *processes,
    size_t capacity,
    size_t *count)
{
    GpuTopError error;
    const GputopDrmSlot *slot;

    GputopDrmContext *context;
    GputopFdinfoClient clients[GPUTOP_MAX_PROCESSES];

    size_t client_count = 0;
    size_t i;

    if (processes == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    slot = gputop_drm_get_slot(backend, device, &error);

    if (slot == NULL) {
        return error;
    }

    context = backend->context;
    *count = 0;

    error = gputop_sysfs_read_fdinfo_clients(
        context->proc_root,
        clients,
        GPUTOP_MAX_PROCESSES,
        &client_count
    );

    if (error != GPUTOP_OK) {
        return error;
    }

    for (i = 0; i < client_count && *count < capacity; i++) {
        if (!gputop_drm_client_matches(slot, context->vendor,
                                       clients[i].pdev,
                                       clients[i].driver)) {
            continue;
        }

        if (!clients[i].has_local) {
            continue;
        }

        processes[*count].pid = clients[i].pid;
        processes[*count].used_bytes = clients[i].local_bytes;
        processes[*count].used_bytes_valid = true;
        (*count)++;
    }

    return GPUTOP_OK;
}

static void drm_shutdown(GpuBackend *backend)
{
    if (backend == NULL) {
        return;
    }

    free(backend->context);
    backend->context = NULL;
    backend->ops = NULL;
}

static const GpuBackendOps drm_ops = {
    .initialize = drm_initialize,
    .discover = drm_discover,
    .get_capabilities = drm_get_capabilities,
    .read_telemetry = drm_read_telemetry,
    .read_processes = drm_read_processes,
    .shutdown = drm_shutdown
};

GpuTopError gputop_drm_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options,
    GputopDrmVendor vendor)
{
    GputopDrmContext *context;

    if (backend == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    context = calloc(1, sizeof(*context));

    if (context == NULL) {
        return GPUTOP_ERROR_MEMORY;
    }

    context->vendor = vendor;
    context->sysfs_root = root_or_default(
        options != NULL ? options->sysfs_root : NULL,
        "/sys"
    );
    context->proc_root = root_or_default(
        options != NULL ? options->proc_root : NULL,
        "/proc"
    );

    backend->ops = &drm_ops;
    backend->context = context;

    return GPUTOP_OK;
}
