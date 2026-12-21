#include "header/config.h"

#include "header/logger.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void gputop_config_defaults(GputopConfig *config)
{
    if (config == NULL) {
        return;
    }

    memset(config, 0, sizeof(*config));
    strcpy(config->backend, "auto");
    config->sample_interval_ms = 1000;
    config->history_capacity = 300;
}

static char *trim(char *text)
{
    char *end;

    while (*text != '\0' && isspace((unsigned char)*text)) {
        text++;
    }

    end = text + strlen(text);

    while (end > text && isspace((unsigned char)end[-1])) {
        end--;
        *end = '\0';
    }

    return text;
}

static GpuTopError parse_positive_size(
    const char *text,
    unsigned long *output)
{
    char *end = NULL;
    unsigned long value = strtoul(text, &end, 10);

    if (end == text || *end != '\0' || value == 0) {
        return GPUTOP_ERROR_IO;
    }

    *output = value;

    return GPUTOP_OK;
}

GpuTopError gputop_config_load_file(
    const char *path,
    GputopConfig *config)
{
    FILE *file;
    char line[256];

    if (path == NULL || config == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    file = fopen(path, "r");

    if (file == NULL) {
        return GPUTOP_ERROR_IO;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char *trimmed = trim(line);
        char *equals;
        char *key;
        char *value;

        if (*trimmed == '\0' || *trimmed == '#') {
            continue;
        }

        equals = strchr(trimmed, '=');

        if (equals == NULL) {
            gputop_log_error("config: ignoring malformed line: %s",
                             trimmed);
            continue;
        }

        *equals = '\0';
        key = trim(trimmed);
        value = trim(equals + 1);

        if (strcmp(key, "backend") == 0) {
            if (strlen(value) >= sizeof(config->backend)) {
                fclose(file);
                return GPUTOP_ERROR_IO;
            }

            strcpy(config->backend, value);
        } else if (strcmp(key, "sample_interval_ms") == 0) {
            unsigned long parsed;

            if (parse_positive_size(value, &parsed) != GPUTOP_OK ||
                parsed > 60000) {
                fclose(file);
                return GPUTOP_ERROR_IO;
            }

            config->sample_interval_ms = (uint32_t)parsed;
        } else if (strcmp(key, "history_capacity") == 0) {
            unsigned long parsed;

            if (parse_positive_size(value, &parsed) != GPUTOP_OK ||
                parsed > 100000) {
                fclose(file);
                return GPUTOP_ERROR_IO;
            }

            config->history_capacity = (size_t)parsed;
        } else {
            gputop_log_error("config: ignoring unknown key: %s", key);
        }
    }

    fclose(file);

    return GPUTOP_OK;
}

GpuTopError gputop_config_load_default(GputopConfig *config)
{
    const char *config_home = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");

    char path[PATH_MAX];
    int written;

    if (config == NULL) {
        return GPUTOP_ERROR_INVALID_ARGUMENT;
    }

    gputop_config_defaults(config);

    if (config_home != NULL && config_home[0] != '\0') {
        written = snprintf(path, sizeof(path),
                           "%s/gputop/config.txt", config_home);
    } else if (home != NULL && home[0] != '\0') {
        written = snprintf(path, sizeof(path),
                           "%s/.config/gputop/config.txt", home);
    } else {
        return GPUTOP_OK;
    }

    if (written < 0 || (size_t)written >= sizeof(path)) {
        return GPUTOP_ERROR_IO;
    }

    if (access(path, F_OK) != 0) {
        return GPUTOP_OK;
    }

    return gputop_config_load_file(path, config);
}
