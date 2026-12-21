#include "header/gpu.h"

#include <assert.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void write_file(
    const char *root,
    const char *relative_path,
    const char *content)
{
    char path[PATH_MAX];
    FILE *file;

    assert(snprintf(path, sizeof(path), "%s/%s",
                    root, relative_path) < (int)sizeof(path));

    file = fopen(path, "w");
    assert(file != NULL);
    assert(fputs(content, file) >= 0);
    assert(fclose(file) == 0);
}

static void remove_tree(const char *path)
{
    DIR *directory = opendir(path);
    struct dirent *entry;

    if (directory != NULL) {
        while ((entry = readdir(directory)) != NULL) {
            char child[PATH_MAX];
            struct stat info;

            if (strcmp(entry->d_name, ".") == 0 ||
                strcmp(entry->d_name, "..") == 0) {
                continue;
            }

            assert(snprintf(child, sizeof(child), "%s/%s",
                            path, entry->d_name) <
                   (int)sizeof(child));

            if (stat(child, &info) == 0 && S_ISDIR(info.st_mode)) {
                remove_tree(child);
            } else {
                assert(unlink(child) == 0);
            }
        }

        closedir(directory);
    }

    assert(rmdir(path) == 0);
}

static void make_dirs(const char *root)
{
    static const char *const dirs[] = {
        "sys",
        "sys/class",
        "sys/class/drm",
        "sys/class/drm/card0",
        "sys/class/drm/card0/device",
        "sys/class/drm/card0/device/hwmon",
        "sys/class/drm/card0/device/hwmon/hwmon0",
        "sys/class/drm/card1",
        "sys/class/drm/card1/device",
        "sys/class/drm/card1/device/hwmon",
        "sys/class/drm/card1/device/hwmon/hwmon1",
        "sys/class/drm/card1/gt",
        "sys/class/drm/card1/gt/gt0",
        "proc",
        "proc/4242",
        "proc/4242/fdinfo",
        "proc/777",
        "proc/777/fdinfo"
    };

    size_t i;

    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        char path[PATH_MAX];

        assert(snprintf(path, sizeof(path), "%s/%s",
                        root, dirs[i]) < (int)sizeof(path));
        assert(mkdir(path, 0755) == 0);
    }
}

int main(void)
{
    char root_template[] = "/tmp/gputop_fixtures_XXXXXX";
    char *root = mkdtemp(root_template);

    char sys_root[PATH_MAX];
    char proc_root[PATH_MAX];

    GpuBackend backend = {0};
    GpuBackendOptions options;

    GpuDevice devices[GPUTOP_MAX_DEVICES];
    GpuTelemetry telemetry;
    GpuProcessInfo processes[GPUTOP_MAX_PROCESSES];

    size_t count = 0;
    size_t process_count = 0;

    assert(root != NULL);

    assert(snprintf(sys_root, sizeof(sys_root), "%s/sys", root) <
           (int)sizeof(sys_root));

    assert(snprintf(proc_root, sizeof(proc_root), "%s/proc", root) <
           (int)sizeof(proc_root));

    make_dirs(root);

    options.sysfs_root = sys_root;
    options.proc_root = proc_root;

    /* AMD fixture tree. */
    write_file(root,
               "sys/class/drm/card0/device/vendor",
               "0x1002\n");

    write_file(root,
               "sys/class/drm/card0/device/gpu_busy_percent",
               "37\n");

    write_file(root,
               "sys/class/drm/card0/device/mem_info_vram_total",
               "17179869184\n");

    write_file(root,
               "sys/class/drm/card0/device/mem_info_vram_used",
               "1073741824\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/temp1_input",
               "55000\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/power1_average",
               "45000000\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/pwm1",
               "128\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/fan1_input",
               "1200\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/freq1_input",
               "1800000000\n");

    write_file(root,
               "sys/class/drm/card0/device/hwmon/hwmon0/freq2_input",
               "7000000000\n");

    write_file(root,
               "proc/4242/fdinfo/3",
               "drm-driver: amdgpu\n"
               "drm-pdev: 0000:03:00.0\n"
               "drm-client-id: 7\n"
               "drm-memory-vram: 256 MiB\n"
               "drm-engine-gfx: 1000 ns\n");

    assert(gputop_amd_backend_create(&backend, &options) == GPUTOP_OK);
    assert(backend.ops->initialize(&backend) == GPUTOP_OK);

    assert(backend.ops->discover(&backend, devices,
                                 GPUTOP_MAX_DEVICES,
                                 &count) == GPUTOP_OK);

    assert(count == 1);

    assert(backend.ops->read_telemetry(&backend, &devices[0],
                                       &telemetry) == GPUTOP_OK);

    assert(telemetry.utilization_valid);
    assert(telemetry.utilization_percent == 37);

    assert(telemetry.temperature_valid);
    assert(telemetry.temperature_celsius == 55.0);

    assert(telemetry.power_valid);
    assert(telemetry.power_mw == 45000);

    assert(telemetry.fan_valid);
    assert(telemetry.fan_percent == 50);

    assert(telemetry.fan_rpm_valid);
    assert(telemetry.fan_rpm == 1200);

    assert(telemetry.core_clock_valid);
    assert(telemetry.core_clock_mhz == 1800);

    assert(telemetry.memory_clock_valid);
    assert(telemetry.memory_clock_mhz == 7000);

    assert(telemetry.memory.valid);
    assert(telemetry.memory.total_bytes == 17179869184ULL);
    assert(telemetry.memory.used_bytes == 1073741824ULL);

    assert(backend.ops->read_processes(
               &backend, &devices[0], processes,
               GPUTOP_MAX_PROCESSES, &process_count) == GPUTOP_OK);

    assert(process_count == 1);
    assert(processes[0].pid == 4242);
    assert(processes[0].used_bytes == 256ULL * 1024ULL * 1024ULL);

    backend.ops->shutdown(&backend);

    /* Intel fixture tree: first sample establishes baselines only. */
    write_file(root,
               "sys/class/drm/card1/device/vendor",
               "0x8086\n");

    write_file(root,
               "sys/class/drm/card1/device/lmem_total_bytes",
               "8589934592\n");

    write_file(root,
               "sys/class/drm/card1/gt/gt0/rps_cur_freq_mhz",
               "1300\n");

    write_file(root,
               "sys/class/drm/card1/device/hwmon/hwmon1/temp1_input",
               "61000\n");

    write_file(root,
               "sys/class/drm/card1/device/hwmon/hwmon1/energy1_input",
               "1000000\n");

    write_file(root,
               "sys/class/drm/card1/device/hwmon/hwmon1/fan1_input",
               "900\n");

    write_file(root,
               "proc/777/fdinfo/3",
               "drm-driver: xe\n"
               "drm-pdev: 0000:00:02.0\n"
               "drm-client-id: 3\n"
               "drm-resident-vram0: 128 MiB\n"
               "drm-cycles-rcs: 500\n"
               "drm-total-cycles-rcs: 1000\n");

    assert(gputop_intel_backend_create(&backend, &options) == GPUTOP_OK);
    assert(backend.ops->initialize(&backend) == GPUTOP_OK);

    assert(backend.ops->discover(&backend, devices,
                                 GPUTOP_MAX_DEVICES,
                                 &count) == GPUTOP_OK);

    assert(count == 1);

    assert(backend.ops->read_telemetry(&backend, &devices[0],
                                       &telemetry) == GPUTOP_OK);

    assert(!telemetry.utilization_valid);
    assert(!telemetry.power_valid);

    assert(telemetry.temperature_valid);
    assert(telemetry.temperature_celsius == 61.0);

    assert(telemetry.core_clock_valid);
    assert(telemetry.core_clock_mhz == 1300);

    assert(telemetry.fan_rpm_valid);
    assert(telemetry.fan_rpm == 900);

    assert(telemetry.memory.valid);
    assert(telemetry.memory.used_bytes ==
           128ULL * 1024ULL * 1024ULL);

    /* Second sample: cycles 750/2000 delta is 250/1000 = 25%. */
    write_file(root,
               "sys/class/drm/card1/device/hwmon/hwmon1/energy1_input",
               "1010000\n");

    write_file(root,
               "proc/777/fdinfo/3",
               "drm-driver: xe\n"
               "drm-pdev: 0000:00:02.0\n"
               "drm-client-id: 3\n"
               "drm-resident-vram0: 128 MiB\n"
               "drm-cycles-rcs: 750\n"
               "drm-total-cycles-rcs: 2000\n");

    assert(backend.ops->read_telemetry(&backend, &devices[0],
                                       &telemetry) == GPUTOP_OK);

    assert(telemetry.utilization_valid);
    assert(telemetry.utilization_percent == 25);
    assert(telemetry.power_valid);

    assert(backend.ops->read_processes(
               &backend, &devices[0], processes,
               GPUTOP_MAX_PROCESSES, &process_count) == GPUTOP_OK);

    assert(process_count == 1);
    assert(processes[0].pid == 777);

    backend.ops->shutdown(&backend);

    remove_tree(root);

    return 0;
}
