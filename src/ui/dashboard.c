#include "header/dashboard.h"

#include "header/gpu.h"

#include <inttypes.h>
#include <locale.h>
#include <ncurses.h>
#include <stdlib.h>

#define UI_HISTORY_MAX 1024

static const char *vendor_name(GpuVendor vendor)
{
    switch (vendor) {
    case GPU_VENDOR_NVIDIA:
        return "nvidia";
    case GPU_VENDOR_AMD:
        return "amd";
    case GPU_VENDOR_INTEL:
        return "intel";
    case GPU_VENDOR_UNKNOWN:
    default:
        return "unknown";
    }
}

static const char *state_name(GpuDeviceState state)
{
    switch (state) {
    case GPU_DEVICE_READY:
        return "READY";
    case GPU_DEVICE_DEGRADED:
        return "DEGRADED";
    case GPU_DEVICE_LOST:
        return "LOST";
    }

    return "?";
}

static void draw_bar(int row, const char *label, uint32_t percent)
{
    int width = COLS - 18;
    int filled;
    int i;

    if (width < 10) {
        width = 10;
    }

    if (percent > 100) {
        percent = 100;
    }

    filled = (int)((percent * (uint32_t)width) / 100);

    mvprintw(row, 2, "%-10s", label);

    for (i = 0; i < width; i++) {
        addch(i < filled ? '#' : '-');
    }

    printw(" %" PRIu32 "%%", percent);
}

/* Returns -1 for invalid samples: graph draws a gap, never a false zero. */
static double sample_value(const GpuTelemetry *sample, int metric)
{
    if (metric == 0) {
        return sample->utilization_valid
            ? (double)sample->utilization_percent / 100.0
            : -1.0;
    }

    if (metric == 1) {
        if (!sample->memory.valid ||
            sample->memory.total_bytes == 0) {
            return -1.0;
        }

        return (double)sample->memory.used_bytes /
               (double)sample->memory.total_bytes;
    }

    return sample->temperature_valid
        ? sample->temperature_celsius / 100.0
        : -1.0;
}

static void draw_graph(
    int top_row,
    const GpuTelemetry *samples,
    size_t count,
    int metric,
    const char *title)
{
    const int height = 6;

    int width = COLS - 6;
    int row;
    int col;

    if (width > 60) {
        width = 60;
    }

    if (width < 10) {
        width = 10;
    }

    mvprintw(top_row, 2, "%s", title);

    for (row = 0; row < height; row++) {
        double threshold =
            (double)(height - row) / (double)height;

        mvprintw(top_row + 1 + row, 2, "|");

        for (col = 0; col < width; col++) {
            size_t index;
            double value;
            char symbol = ' ';

            if (count == 0) {
                addch((chtype)(unsigned char)symbol);
                continue;
            }

            index = count > (size_t)width
                ? count - (size_t)width + (size_t)col
                : (size_t)col;

            value = index < count
                ? sample_value(&samples[index], metric)
                : -1.0;

            if (value >= threshold) {
                symbol = '*';
            }

            addch((chtype)(unsigned char)symbol);
        }
    }
}

int gputop_ui_run(GpuSampler *sampler)
{
    GpuSnapshot *snapshot;
    GpuTelemetry *history;

    size_t history_count = 0;
    size_t selected = 0;

    int key = 0;

    if (sampler == NULL) {
        return 1;
    }

    snapshot = calloc(1, sizeof(*snapshot));
    history = calloc(UI_HISTORY_MAX, sizeof(*history));

    if (snapshot == NULL || history == NULL) {
        free(snapshot);
        free(history);
        return 1;
    }

    setlocale(LC_ALL, "");
    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    timeout(100);

    while (key != 'q' && key != 27) {
        GpuDevice *device;
        GpuTelemetry *telemetry;

        size_t i;
        int row;

        (void)gputop_sampler_snapshot_copy(sampler, snapshot);
        erase();

        if (COLS < 56 || LINES < 24) {
            mvprintw(0, 0, "terminal too small (%dx%d)",
                     COLS, LINES);
            refresh();
            key = getch();
            continue;
        }

        if (snapshot->device_count == 0) {
            mvprintw(0, 2, "no GPU found - q quits");
            refresh();
            key = getch();
            continue;
        }

        if (selected >= snapshot->device_count) {
            selected = 0;
        }

        history_count = 0;

        (void)gputop_sampler_history_snapshot(
            sampler,
            selected,
            history,
            UI_HISTORY_MAX,
            &history_count
        );

        device = &snapshot->devices[selected];
        telemetry = &snapshot->telemetry[selected];

        attron(A_BOLD);
        mvprintw(0, 2, "%s [%s] [%s] index=%" PRIu32 " %s",
                 device->name,
                 vendor_name(device->vendor),
                 state_name(snapshot->states[selected]),
                 device->index,
                 device->uuid);
        attroff(A_BOLD);

        if (telemetry->utilization_valid) {
            draw_bar(2, "util", telemetry->utilization_percent);
        } else {
            mvprintw(2, 2, "util       N/A");
        }

        if (telemetry->fan_valid) {
            draw_bar(3, "fan", telemetry->fan_percent);
        } else if (telemetry->fan_rpm_valid) {
            mvprintw(3, 2, "fan        %" PRIu32 " RPM",
                     telemetry->fan_rpm);
        } else {
            mvprintw(3, 2, "fan        N/A");
        }

        if (telemetry->temperature_valid) {
            mvprintw(4, 2, "temp       %.1f C",
                     telemetry->temperature_celsius);
        } else {
            mvprintw(4, 2, "temp       N/A");
        }

        if (telemetry->power_valid) {
            mvprintw(5, 2, "power      %" PRIu32 " mW",
                     telemetry->power_mw);
        } else {
            mvprintw(5, 2, "power      N/A");
        }

        if (telemetry->core_clock_valid) {
            mvprintw(6, 2, "core clock %" PRIu32 " MHz",
                     telemetry->core_clock_mhz);
        } else {
            mvprintw(6, 2, "core clock N/A");
        }

        if (telemetry->memory.valid) {
            mvprintw(7, 2, "memory     %" PRIu64 "/%" PRIu64 " bytes",
                     telemetry->memory.used_bytes,
                     telemetry->memory.total_bytes);
        } else {
            mvprintw(7, 2, "memory     N/A");
        }

        draw_graph(9, history, history_count, 0,
                   "utilization history");

        row = 17;
        mvprintw(row++, 2, "processes");

        for (i = 0;
             i < snapshot->process_counts[selected] &&
             row < LINES - 2;
             i++) {
            GpuProcessInfo *process =
                &snapshot->processes[selected][i];

            if (process->used_bytes_valid) {
                mvprintw(row, 2,
                         "  pid %" PRIu32 "  %" PRIu64 " bytes",
                         process->pid,
                         process->used_bytes);
            } else {
                mvprintw(row, 2, "  pid %" PRIu32 "  N/A",
                         process->pid);
            }

            row++;
        }

        mvprintw(LINES - 1, 2,
                 "q quit  Tab/Down next device  "
                 "Shift-Tab/Up previous");

        refresh();
        key = getch();

        if ((key == '\t' || key == KEY_DOWN) &&
            snapshot->device_count > 0) {
            selected = (selected + 1) % snapshot->device_count;
        } else if ((key == KEY_BTAB || key == KEY_UP) &&
                   snapshot->device_count > 0) {
            selected = selected == 0
                ? snapshot->device_count - 1
                : selected - 1;
        }
    }

    endwin();
    free(snapshot);
    free(history);

    return 0;
}
