# GPUtop

GPUtop is a terminal monitor for graphics cards. It shows utilization,
temperature, power draw, clocks, memory use, and the processes using the
GPU. It runs in one thread for sampling and one for drawing, so it stays
cheap while it runs.

It works on NVIDIA, AMD, and Intel GPUs. Each vendor has its own backend
behind one shared interface.

## Example
Below is the example output of `gputop`.
<img src="./public/screenshot.png" alt="screenshot">

## Setup

### For NixOS

You need Nix with flakes enabled. From the project directory:

```bash
nix develop
```

That gives you the compiler, CMake, ncurses and NVML headers, clang tools,
cppcheck, and valgrind. On NixOS the headers do not exist outside this
shell, so build inside it.

Install the program:

```bash
sh install.sh
```

`install.sh` builds a Release binary and copies it to `~/.local/bin/gputop`.
If that directory is not in your `PATH`, the script tells you. Add it with:

```bash
export PATH="$HOME/.local/bin:$PATH"
```

### Other Linux distros

You need:

- GCC or Clang with C17 support
- CMake 3.20 or newer
- ncurses development headers
- NVML headers (only for the NVIDIA backend; without them the build still
  works and falls back to the other backends)

Build and install by hand:

```bash
git clone https://github.com/phattar4phan/gputop.git
cd gputop/

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
mkdir -p ~/.local/bin
cp build/gputop ~/.local/bin/gputop
```

Or run `sh install.sh`, which does the same thing.

## Usage

Run it:

```bash
gputop
```

There are no flags. On start it picks the backend in this order and uses
the first one that finds a GPU:

1. NVIDIA (NVML)
2. AMD (DRM/sysfs)
3. Intel (DRM/sysfs)
4. Mock GPU, with a notice on stderr (`gputop: no GPU found, using mock`)

The mock exists so the UI can be tested on machines without a supported
GPU. It prints made-up numbers. Real runs on your RTX 3050 will use NVML.

### Keys

| Key | Action |
| --- | --- |
| `q` or `Esc` | Quit |
| `Tab` or `Down` | Next GPU |
| `Shift-Tab` or `Up` | Previous GPU |

### What you see

Each GPU shows utilization, fan, temperature, power, core clock, memory
clock, memory used/total, and a process list. Under that is a utilization
graph. Invalid samples leave gaps in the graph instead of dropping to zero.

`N/A` means the driver did not report that metric. A laptop GPU without a
fan sensor, for example, shows `fan N/A`. Metrics are never invented, and
`0` is a real reading, not a placeholder.

Next to the GPU name you will see one of three states:

- `READY` — telemetry is coming in.
- `DEGRADED` — the GPU answered, but no useful metric did.
- `LOST` — reads started failing, for example after a driver reset or
  unplug. Sampling continues and the GPU comes back on its own when reads
  work again.

If the terminal is smaller than 56×24, GPUtop says so instead of drawing a
broken layout. Resize the terminal and it carries on.

### Piped output

When stdin is not a terminal, GPUtop prints one line per sample instead of
drawing the UI:

```text
NVIDIA GeForce RTX 3050 Laptop GPU [READY] util=2% temp=47.0C power=4231mW mem=1315962880/4294967296
```

Stop it with Ctrl+C.

### Configuration

No config file is needed. Defaults are a 1000 ms sample interval and a
300-sample history.

To change them, create `~/.config/gputop/config.txt` (or
`$XDG_CONFIG_HOME/gputop/config.txt`):

```ini
backend=auto
sample_interval_ms=1000
history_capacity=300
```

`backend` accepts `auto`, `nvidia`, `amd`, `intel`, or `mock`. Unknown keys
and malformed lines are logged and skipped; a value that fails to parse
stops startup with an error.

Two environment variables exist for testing against a captured sysfs/proc
tree (see "Testing" below). Leave them unset in normal use:

```bash
GPUTOP_SYSFS_ROOT=/path/to/capture/sys
GPUTOP_PROC_ROOT=/path/to/capture/proc
gputop
```

## Where the numbers come from

Every value is measured through the kernel driver or the vendor library.
Nothing is estimated.

| Vendor | Source | Notes |
| --- | --- | --- |
| NVIDIA | NVML | Utilization, temperature, power, clocks, memory, process list. Kernel sysfs exposes almost nothing useful on this driver. |
| AMD | `/sys/class/drm` + hwmon | `gpu_busy_percent`, `mem_info_vram_*`, hwmon temperature/power/fan/clocks. On APUs the power reading includes the CPU. |
| Intel | `/sys/class/drm` + hwmon + `/proc/<pid>/fdinfo` | Utilization and power come from counter deltas between samples, so the first sample after start shows `N/A` for those two. |

AMD and Intel share one DRM backend with per-vendor probing. Paths are
searched by name instead of assumed, because they differ between the i915
and xe drivers and between GPU generations. A metric that cannot be found
reports as unavailable.

Cap: power readings above 2000 W, temperatures above 200 °C, and similar
out-of-range values are treated as invalid rather than shown.

## Architecture

The UI never talks to NVML, sysfs, or any vendor API. Everything goes
through the backend interface, and the sampler thread owns all hardware
reads.

```text
                 APPLICATION
                      |
          +-----------+-----------+
          |                       |
    PRESENTATION              CORE ENGINE
    ncursesw UI                Sampling
    Dashboard                  Aggregation
    Graphs                     History
    Input                      Alerts
          |                       |
          +-----------+-----------+
                      |
              GPU ABSTRACTION
          Device discovery / API
                      |
          +-----------+-----------+
          |           |           |
        NVIDIA       AMD        Intel
         NVML      DRM/sysfs   DRM/sysfs
          |           |           |
          +-----------+-----------+
                      |
               Linux kernel
                GPU drivers
```

How a sample flows:

1. The sampler thread wakes every `sample_interval_ms`, rediscovers
   devices, and reads telemetry plus the process list through the backend.
2. It writes the result into a snapshot guarded by one mutex, and appends
   the telemetry to a bounded ring-buffer history for the selected GPU.
3. The UI thread copies the snapshot, draws it, and waits for input. It
   never blocks on hardware.

Per-metric failures do not kill the sample. Each metric is validated on
its own; a failed one comes back with its `*_valid` flag cleared. Device
loss (NVML `GPU_IS_LOST`, DRM read errors) marks that GPU `LOST` while the
others keep sampling. Identifiers are stable across samples — UUID on
NVIDIA, PCI address on AMD/Intel — so a reappearing GPU is recognized.

Memory is stored in bytes and power in milliwatts everywhere in the code.
Conversion to `%`, `°C`, or `MiB` happens only when printing.

### Layout

```text
include/header/   public headers (error, telemetry, gpu, sampler, ...)
src/main.c        startup, backend selection, headless mode
src/core/         sampler thread, history ring, config parser
src/gpu/          backend interface helpers
src/gpu/nvidia/   NVML backend
src/gpu/amd/      AMD entry point
src/gpu/intel/    Intel telemetry reads
src/gpu/utils/    logger, monotonic clock
src/ui/           ncurses dashboard
tests/            unit tests and AMD/Intel fixture tests
scripts/          format, test, sysfs capture
```

## Testing

Inside the devshell:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

`sh scripts/test.sh` does the same and also runs valgrind on the fixture
and mock tests when valgrind is available. Add
`-DGPUTOP_ENABLE_ASAN=ON` for an AddressSanitizer build.

The AMD and Intel backends are tested against fixture trees: fake
`sys/…` and `proc/…` directories built by `tests/test_fixtures.c`. They
cover a full AMD dGPU, an Intel xe-style tree with first-sample baselines,
counter deltas, and per-process memory. No AMD or Intel hardware was
available during development, so these backends are verified against
kernel-documented sysfs paths and fixture captures, not real cards.

To capture a real tree on an AMD or Intel machine and replay it here:

```bash
sh scripts/capture_sysfs.sh capture.tar.gz
tar -xzf capture.tar.gz
GPUTOP_SYSFS_ROOT=$PWD/sys GPUTOP_PROC_ROOT=$PWD/proc gputop
```

Formatting follows `.clang-format`; run `sh scripts/format.sh` inside the
devshell.

## Troubleshooting

**It says "no GPU found, using mock" on an NVIDIA machine.** The NVML
library or headers were not found at build time, or `nvmlInit` failed.
Check that the driver is loaded (`nvidia-smi` works) and rebuild inside
`nix develop`.

**A metric shows `N/A`.** The driver is not reporting it on this GPU. That
is expected for some laptop fans, integrated-memory totals on Intel, and
the first Intel sample.

**Nothing draws.** The terminal is likely smaller than 56×24, or stdin is
a pipe. Piped runs print lines instead of drawing; use a real terminal
for the UI.

**Startup fails with a config error.** Something in
`~/.config/gputop/config.txt` has a bad value. Fix the line it names in
the error message, or remove the file to use defaults.
