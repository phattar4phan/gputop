#include "drm_backend.h"

#include "header/time.h"
#include "sysfs_util.h"

#include <string.h>

static bool client_matches(
    const GputopDrmSlot *slot,
    const GputopFdinfoClient *client)
{
    return gputop_drm_client_matches(slot, GPUTOP_DRM_INTEL,
                                     client->pdev, client->driver);
}

GpuTopError gputop_intel_read_telemetry(
    GputopDrmSlot *slot,
    const char *proc_root,
    GpuTelemetry *output)
{
    static const char *const temperature_paths[] = {
        "temp1_input",
        "temp2_input",
        "temp3_input"
    };

    static const char *const fan_pwm_paths[] = {
        "pwm1"
    };

    static const char *const fan_rpm_paths[] = {
        "fan1_input"
    };

    static const char *const energy_paths[] = {
        "energy1_input"
    };

    static const char *const clock_names[] = {
        "rps_cur_freq_mhz",
        "act_freq",
        "cur_freq"
    };

    static const char *const total_names[] = {
        "lmem_total_bytes",
        "vram_total_bytes"
    };

    GputopFdinfoClient clients[GPUTOP_MAX_PROCESSES];

    size_t client_count = 0;
    size_t i;

    uint64_t value;
    uint64_t total = 0;
    uint64_t local_used = 0;

    uint64_t busy_ns = 0;
    uint64_t cycles_busy = 0;
    uint64_t cycles_total = 0;

    bool has_cycles = false;
    bool has_total = false;

    uint64_t now_ns = gputop_now_ns();

    memset(output, 0, sizeof(*output));

    if (slot->has_hwmon) {
        if (gputop_sysfs_first_u64(slot->hwmon_dir,
                                   temperature_paths, 3,
                                   &value) == GPUTOP_OK &&
            value <= 200000) {
            /* hwmon temperature is millidegree Celsius. */
            output->temperature_celsius = (double)value / 1000.0;
            output->temperature_valid = true;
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
                                   energy_paths, 1,
                                   &value) == GPUTOP_OK) {
            if (slot->energy_valid &&
                now_ns > slot->last_energy_ns &&
                value >= slot->last_energy_uj) {
                double elapsed_s =
                    (double)(now_ns - slot->last_energy_ns) / 1e9;

                double power_mw =
                    (double)(value - slot->last_energy_uj) /
                    elapsed_s / 1000.0;

                if (power_mw >= 0.0 && power_mw <= 2000000.0) {
                    output->power_mw = (uint32_t)power_mw;
                    output->power_valid = true;
                }
            }

            /* First sample and counter resets only set the baseline. */
            slot->last_energy_uj = value;
            slot->last_energy_ns = now_ns;
            slot->energy_valid = true;
        }
    }

    for (i = 0; i < sizeof(clock_names) / sizeof(clock_names[0]); i++) {
        char path[PATH_MAX];

        if (gputop_sysfs_find_by_name(slot->card_dir,
                                      clock_names[i], 4,
                                      path, sizeof(path)) == GPUTOP_OK &&
            gputop_sysfs_read_u64_file(path, &value) == GPUTOP_OK) {
            output->core_clock_mhz = (uint32_t)value;
            output->core_clock_valid = true;
            break;
        }
    }

    for (i = 0;
         i < sizeof(total_names) / sizeof(total_names[0]) && !has_total;
         i++) {
        char path[PATH_MAX];

        if (gputop_sysfs_find_by_name(slot->card_dir,
                                      total_names[i], 4,
                                      path, sizeof(path)) == GPUTOP_OK &&
            gputop_sysfs_read_u64_file(path, &total) == GPUTOP_OK) {
            has_total = true;
        }
    }

    if (gputop_sysfs_read_fdinfo_clients(proc_root, clients,
                                         GPUTOP_MAX_PROCESSES,
                                         &client_count) == GPUTOP_OK) {
        for (i = 0; i < client_count; i++) {
            if (!client_matches(slot, &clients[i])) {
                continue;
            }

            busy_ns += clients[i].engine_ns;

            if (clients[i].has_cycles) {
                has_cycles = true;
                cycles_busy += clients[i].cycles_busy;
                cycles_total += clients[i].cycles_total;
            }

            if (clients[i].has_local) {
                local_used += clients[i].local_bytes;
            }
        }

        if (slot->fdinfo_valid && now_ns > slot->last_delta_ns) {
            if (has_cycles && cycles_total > slot->last_total &&
                cycles_busy >= slot->last_busy) {
                uint64_t busy_delta = cycles_busy - slot->last_busy;
                uint64_t total_delta = cycles_total - slot->last_total;
                uint64_t percent = (busy_delta * 100) / total_delta;

                if (percent <= 100) {
                    output->utilization_percent = (uint32_t)percent;
                    output->utilization_valid = true;
                }
            } else if (!has_cycles && busy_ns >= slot->last_busy) {
                double elapsed_s =
                    (double)(now_ns - slot->last_delta_ns) / 1e9;

                double percent =
                    (double)(busy_ns - slot->last_busy) /
                    elapsed_s / 1e7;

                if (percent <= 100.0) {
                    output->utilization_percent = (uint32_t)percent;
                    output->utilization_valid = true;
                }
            }
        }

        slot->last_busy = has_cycles ? cycles_busy : busy_ns;
        slot->last_total = cycles_total;
        slot->last_delta_ns = now_ns;
        slot->fdinfo_valid = true;
    }

    if (has_total) {
        output->memory.total_bytes = total;
        output->memory.used_bytes = local_used;
        output->memory.valid = true;
    }

    output->timestamp_ns = now_ns;

    return GPUTOP_OK;
}

GpuTopError gputop_intel_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options)
{
    return gputop_drm_backend_create(backend, options, GPUTOP_DRM_INTEL);
}
