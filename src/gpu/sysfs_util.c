#include "sysfs_util.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static GpuTopError join_path(
    const char *directory,
    const char *name,
    char *output,
    size_t capacity)
{
    int written = snprintf(output, capacity, "%s/%s", directory, name);

    if (written < 0 || (size_t)written >= capacity) {
        return GPUTOP_ERROR_IO;
    }

    return GPUTOP_OK;
}

static bool all_digits(const char *text)
{
    if (text == NULL || *text == '\0') {
        return false;
    }

    while (*text != '\0') {
        if (!isdigit((unsigned char)*text)) {
            return false;
        }

        text++;
    }

    return true;
}

GpuTopError gputop_sysfs_read_text_file(
    const char *path,
    char *output,
    size_t capacity)
{
    FILE *file;
    size_t length;

    if (path == NULL || output == NULL || capacity == 0) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return GPUTOP_ERROR_IO;
    }

    if (fgets(output, (int)capacity, file) == NULL) {
        fclose(file);
        return GPUTOP_ERROR_IO;
    }

    fclose(file);

    length = strlen(output);

    while (length > 0 &&
           (output[length - 1] == '\n' ||
            output[length - 1] == '\r')) {
        output[length - 1] = '\0';
        length--;
    }

    return GPUTOP_OK;
}

GpuTopError gputop_sysfs_read_u64_file(
    const char *path,
    uint64_t *output)
{
    char buffer[128];
    char *end = NULL;
    unsigned long long value;
    GpuTopError error;

    if (output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    error = gputop_sysfs_read_text_file(path, buffer, sizeof(buffer));

    if (error != GPUTOP_OK) {
        return error;
    }

    {
        char *text = buffer;

        while (*text == ' ' || *text == '\t') {
            text++;
        }

        if (*text == '-') {
            return GPUTOP_ERROR_IO;
        }

        value = strtoull(text, &end, 0);

        if (end == text || *end != '\0') {
            return GPUTOP_ERROR_IO;
        }
    }

    *output = (uint64_t)value;

    return GPUTOP_OK;
}

GpuTopError gputop_sysfs_first_u64(
    const char *base_directory,
    const char *const *relative_paths,
    size_t relative_count,
    uint64_t *output)
{
    char path[PATH_MAX];
    size_t i;

    if (base_directory == NULL || relative_paths == NULL ||
        output == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    for (i = 0; i < relative_count; i++) {
        if (join_path(base_directory, relative_paths[i],
                      path, sizeof(path)) != GPUTOP_OK) {
            continue;
        }

        if (gputop_sysfs_read_u64_file(path, output) == GPUTOP_OK) {
            return GPUTOP_OK;
        }
    }

    return GPUTOP_ERROR_IO;
}

GpuTopError gputop_sysfs_find_hwmon(
    const char *device_directory,
    char *output,
    size_t capacity)
{
    char hwmon_directory[PATH_MAX];

    DIR *directory;
    struct dirent *entry;

    GpuTopError error;

    if (device_directory == NULL || output == NULL || capacity == 0) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    error = join_path(device_directory, "hwmon",
                      hwmon_directory, sizeof(hwmon_directory));

    if (error != GPUTOP_OK) {
        return error;
    }

    directory = opendir(hwmon_directory);

    if (directory == NULL) {
        return GPUTOP_ERROR_DEVICE_NOT_FOUND;
    }

    while ((entry = readdir(directory)) != NULL) {
        if (strncmp(entry->d_name, "hwmon", 5) == 0 &&
            all_digits(entry->d_name + 5)) {
            error = join_path(hwmon_directory, entry->d_name,
                              output, capacity);
            closedir(directory);
            return error;
        }
    }

    closedir(directory);

    return GPUTOP_ERROR_DEVICE_NOT_FOUND;
}

static GpuTopError find_by_name_rec(
    const char *directory_path,
    const char *file_name,
    int depth,
    int max_depth,
    char *output,
    size_t capacity)
{
    DIR *directory = opendir(directory_path);
    struct dirent *entry;

    if (directory == NULL) {
        return GPUTOP_ERROR_IO;
    }

    while ((entry = readdir(directory)) != NULL) {
        char path[PATH_MAX];
        struct stat info;

        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        if (join_path(directory_path, entry->d_name,
                      path, sizeof(path)) != GPUTOP_OK) {
            continue;
        }

        if (stat(path, &info) != 0) {
            continue;
        }

        if (S_ISREG(info.st_mode) &&
            strcmp(entry->d_name, file_name) == 0) {
            if (strlen(path) >= capacity) {
                closedir(directory);
                return GPUTOP_ERROR_IO;
            }

            strcpy(output, path);
            closedir(directory);
            return GPUTOP_OK;
        }

        if (S_ISDIR(info.st_mode) && depth < max_depth &&
            find_by_name_rec(path, file_name, depth + 1, max_depth,
                             output, capacity) == GPUTOP_OK) {
            closedir(directory);
            return GPUTOP_OK;
        }
    }

    closedir(directory);

    return GPUTOP_ERROR_DEVICE_NOT_FOUND;
}

GpuTopError gputop_sysfs_find_by_name(
    const char *base_directory,
    const char *file_name,
    int max_depth,
    char *output,
    size_t capacity)
{
    if (base_directory == NULL || file_name == NULL ||
        output == NULL || capacity == 0) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    return find_by_name_rec(base_directory, file_name, 0, max_depth,
                            output, capacity);
}

GpuTopError gputop_sysfs_scan_cards(
    const char *sysfs_root,
    uint32_t pci_vendor_id,
    GpuVendor vendor,
    const char *name_prefix,
    GpuDevice *devices,
    size_t capacity,
    size_t *count,
    char card_paths[][PATH_MAX],
    char device_paths[][PATH_MAX])
{
    char drm_root[PATH_MAX];

    DIR *directory;
    struct dirent *entry;

    if (sysfs_root == NULL || name_prefix == NULL ||
        devices == NULL || count == NULL ||
        card_paths == NULL || device_paths == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    *count = 0;

    if (snprintf(drm_root, sizeof(drm_root), "%s/class/drm",
                 sysfs_root) >= (int)sizeof(drm_root)) {
        return GPUTOP_ERROR_IO;
    }

    directory = opendir(drm_root);

    if (directory == NULL) {
        return GPUTOP_ERROR_IO;
    }

    while ((entry = readdir(directory)) != NULL) {
        char card_path[PATH_MAX];
        char device_path[PATH_MAX];
        char vendor_path[PATH_MAX];
        char vendor_text[32];

        char *end = NULL;
        unsigned long value;
        int written;

        if (*count >= capacity) {
            break;
        }

        if (strncmp(entry->d_name, "card", 4) != 0) {
            continue;
        }

        if (!all_digits(entry->d_name + 4)) {
            continue;
        }

        written = snprintf(card_path, sizeof(card_path), "%s/%s",
                           drm_root, entry->d_name);

        if (written < 0 || (size_t)written >= sizeof(card_path)) {
            continue;
        }

        if (join_path(card_path, "device",
                      device_path, sizeof(device_path)) != GPUTOP_OK) {
            continue;
        }

        if (join_path(device_path, "vendor",
                      vendor_path, sizeof(vendor_path)) != GPUTOP_OK) {
            continue;
        }

        if (gputop_sysfs_read_text_file(vendor_path, vendor_text,
                                        sizeof(vendor_text)) != GPUTOP_OK) {
            continue;
        }

        value = strtoul(vendor_text, &end, 0);

        if (end == vendor_text || (uint32_t)value != pci_vendor_id) {
            continue;
        }

        memset(&devices[*count], 0, sizeof(devices[*count]));

        written = snprintf(devices[*count].name,
                           sizeof(devices[*count].name),
                           "%s GPU", name_prefix);

        if (written < 0 ||
            (size_t)written >= sizeof(devices[*count].name)) {
            continue;
        }

        devices[*count].vendor = vendor;
        devices[*count].index = (uint32_t)*count;

        {
            char resolved[PATH_MAX];

            if (realpath(device_path, resolved) != NULL) {
                char *segment = strrchr(resolved, '/');

                if (segment != NULL && strlen(segment + 1) == 12) {
                    strncpy(devices[*count].pci_address,
                            segment + 1,
                            sizeof(devices[*count].pci_address) - 1);
                }
            }
        }

        strcpy(card_paths[*count], card_path);
        strcpy(device_paths[*count], device_path);
        (*count)++;
    }

    closedir(directory);

    return GPUTOP_OK;
}

static bool parse_memory_value(const char *text, uint64_t *output)
{
    char *end = NULL;
    unsigned long long value = strtoull(text, &end, 10);
    uint64_t multiplier = 1;

    if (end == text) {
        return false;
    }

    while (*end == ' ') {
        end++;
    }

    if (strncmp(end, "KiB", 3) == 0) {
        multiplier = 1024ULL;
    } else if (strncmp(end, "MiB", 3) == 0) {
        multiplier = 1024ULL * 1024ULL;
    }

    *output = (uint64_t)value * multiplier;

    return true;
}

GpuTopError gputop_sysfs_read_fdinfo_clients(
    const char *proc_root,
    GputopFdinfoClient *clients,
    size_t capacity,
    size_t *count)
{
    DIR *proc_directory;
    struct dirent *proc_entry;

    if (proc_root == NULL || clients == NULL || count == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    memset(clients, 0, capacity * sizeof(*clients));
    *count = 0;

    proc_directory = opendir(proc_root);

    if (proc_directory == NULL) {
        return GPUTOP_ERROR_IO;
    }

    while ((proc_entry = readdir(proc_directory)) != NULL) {
        char fdinfo_directory_path[PATH_MAX];

        DIR *fdinfo_directory;
        struct dirent *fdinfo_entry;

        if (!all_digits(proc_entry->d_name)) {
            continue;
        }

        if (snprintf(fdinfo_directory_path,
                     sizeof(fdinfo_directory_path),
                     "%s/%s/fdinfo",
                     proc_root, proc_entry->d_name) >=
            (int)sizeof(fdinfo_directory_path)) {
            continue;
        }

        fdinfo_directory = opendir(fdinfo_directory_path);

        if (fdinfo_directory == NULL) {
            continue;
        }

        while ((fdinfo_entry = readdir(fdinfo_directory)) != NULL) {
            char path[PATH_MAX];
            char line[256];

            FILE *file;
            GputopFdinfoClient client;

            uint64_t resident_local = 0;
            uint64_t memory_local = 0;

            bool saw_resident = false;
            bool saw_memory = false;
            bool duplicate = false;

            size_t i;

            memset(&client, 0, sizeof(client));
            client.pid =
                (uint32_t)strtoul(proc_entry->d_name, NULL, 10);
            client.client_id = UINT32_MAX;

            if (join_path(fdinfo_directory_path, fdinfo_entry->d_name,
                          path, sizeof(path)) != GPUTOP_OK) {
                continue;
            }

            file = fopen(path, "r");

            if (file == NULL) {
                continue;
            }

            while (fgets(line, sizeof(line), file) != NULL) {
                char *colon = strchr(line, ':');
                uint64_t bytes;

                if (colon == NULL) {
                    continue;
                }

                if (strncmp(line, "drm-driver:", 11) == 0) {
                    char *value = colon + 1;

                    while (*value == ' ') {
                        value++;
                    }

                    value[strcspn(value, " \t\r\n")] = '\0';
                    strncpy(client.driver, value,
                            sizeof(client.driver) - 1);
                } else if (strncmp(line, "drm-pdev:", 9) == 0) {
                    char *value = colon + 1;

                    while (*value == ' ') {
                        value++;
                    }

                    value[strcspn(value, " \t\r\n")] = '\0';
                    strncpy(client.pdev, value,
                            sizeof(client.pdev) - 1);
                } else if (strncmp(line, "drm-client-id:", 14) == 0) {
                    client.client_id =
                        (uint32_t)strtoul(colon + 1, NULL, 10);
                } else if (strncmp(line, "drm-engine-capacity-", 20) == 0) {
                    continue;
                } else if (strncmp(line, "drm-engine-", 11) == 0) {
                    client.engine_ns +=
                        (uint64_t)strtoull(colon + 1, NULL, 10);
                } else if (strncmp(line, "drm-total-cycles-", 17) == 0) {
                    client.cycles_total +=
                        (uint64_t)strtoull(colon + 1, NULL, 10);
                    client.has_cycles = true;
                } else if (strncmp(line, "drm-cycles-", 11) == 0) {
                    client.cycles_busy +=
                        (uint64_t)strtoull(colon + 1, NULL, 10);
                    client.has_cycles = true;
                } else if (strncmp(line, "drm-resident-", 13) == 0) {
                    const char *region = line + 13;

                    if ((strncmp(region, "vram", 4) == 0 ||
                         strncmp(region, "lmem", 4) == 0) &&
                        parse_memory_value(colon + 1, &bytes)) {
                        resident_local += bytes;
                        saw_resident = true;
                    }
                } else if (strncmp(line, "drm-memory-", 11) == 0) {
                    /* Deprecated alias of resident, used by amdgpu. */
                    const char *region = line + 11;

                    if ((strncmp(region, "vram", 4) == 0 ||
                         strncmp(region, "lmem", 4) == 0) &&
                        parse_memory_value(colon + 1, &bytes)) {
                        memory_local += bytes;
                        saw_memory = true;
                    }
                }
            }

            fclose(file);

            if (saw_resident) {
                client.local_bytes = resident_local;
                client.has_local = true;
            } else if (saw_memory) {
                client.local_bytes = memory_local;
                client.has_local = true;
            }

            if (client.client_id != UINT32_MAX) {
                for (i = 0; i < *count; i++) {
                    if (clients[i].pid == client.pid &&
                        clients[i].client_id == client.client_id) {
                        duplicate = true;
                        break;
                    }
                }
            }

            /* Same drm_file seen via several fds counts once. */
            if (duplicate) {
                continue;
            }

            if (*count < capacity) {
                clients[(*count)++] = client;
            }
        }

        closedir(fdinfo_directory);
    }

    closedir(proc_directory);

    return GPUTOP_OK;
}
