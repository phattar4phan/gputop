# GPUtop

## IMPORTANT
- DON'T WRITE THE CODE YOURSELF UNLESS I GAVE YOU PERMISSION, IF NO PERMISSION IS GIVEN, THEN ONLY OUTPUT THE CODE TO CHAT.
- ONLY ADD COMMENTS TO EXPLAIN "WHY"

## Project vision

Build **GPUtop**, a Linux-first, low-overhead, cross-vendor GPU
monitoring application with a C17 backend and an interactive terminal
interface.

The goal is to provide a `btop`-style experience dedicated to GPUs, with
reliable hardware telemetry, process monitoring, historical graphs, and
developer-focused diagnostics.

Core principles:

- Pure C backend; no C++ or Rust.
- Modular architecture with vendor-specific backends.
- Accurate telemetry and explicit handling of unsupported metrics.
- Low CPU and memory overhead.
- No root requirement by default.
- Testability without physical GPU hardware.

## 1. Technology stack

  Component         Technology
  ----------------- -------------------------------------
  Language          C17
  Build system      CMake
  Compiler          GCC / Clang
  GPU abstraction   Custom C interface
  NVIDIA backend    NVML
  AMD backend       Linux DRM/sysfs
  Intel backend     Linux DRM/sysfs
  Terminal UI       ncursesw
  Configuration     TOML-compatible parser or libconfig
  Testing           CTest + Unity
  Static analysis   clang-tidy, cppcheck
  Memory analysis   AddressSanitizer, UBSan, Valgrind
  Documentation     Doxygen
  Concurrency       POSIX threads

C17 is a practical baseline because it has mature compiler and tooling
support. Consider C23 only when a concrete feature justifies it.

## 2. Architecture

Use a layered architecture:

``` text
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

**Architecture rule:** The UI must never communicate directly with NVML,
sysfs, or vendor-specific APIs. All hardware access must go through the
GPU abstraction layer.

## 3. Suggested repository structure

``` text
gputop/
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
├── README.md
├── CONTRIBUTING.md
├── CHANGELOG.md
│
├── include/
│   └── gputop/
│       ├── gpu.h
│       ├── device.h
│       ├── telemetry.h
│       ├── process.h
│       ├── sampler.h
│       ├── history.h
│       └── error.h
│
├── src/
│   ├── main.c
│   ├── core/
│   │   ├── app.c
│   │   ├── sampler.c
│   │   ├── history.c
│   │   ├── aggregator.c
│   │   └── alert.c
│   ├── gpu/
│   │   ├── gpu.c
│   │   ├── device.c
│   │   ├── discovery.c
│   │   ├── nvidia/
│   │   │   ├── nvml_backend.c
│   │   │   └── nvml_process.c
│   │   ├── amd/
│   │   │   ├── amd_backend.c
│   │   │   └── amd_sysfs.c
│   │   └── intel/
│   │       ├── intel_backend.c
│   │       └── intel_sysfs.c
│   ├── ui/
│   │   ├── terminal.c
│   │   ├── dashboard.c
│   │   ├── widgets.c
│   │   ├── graphs.c
│   │   └── input.c
│   ├── platform/
│   │   ├── linux.c
│   │   ├── filesystem.c
│   │   └── process.c
│   └── utils/
│       ├── logger.c
│       ├── memory.c
│       └── time.c
│
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── fixtures/
│   └── mock/
│
├── docs/
│   ├── architecture.md
│   ├── gpu-backends.md
│   └── contributing.md
│
└── scripts/
    ├── format.sh
    └── test.sh
```

Do not create empty files just to match this tree. Introduce modules
when their responsibilities exist.

## 4. GPU abstraction and telemetry model

A common telemetry model should represent different vendors without
assuming every GPU exposes the same metrics.

Example `include/gputop/telemetry.h`:

``` c
#ifndef GPUTOP_TELEMETRY_H
#define GPUTOP_TELEMETRY_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t used_bytes;
    uint64_t total_bytes;
    bool valid;
} GpuMemory;

typedef struct {
    uint32_t utilization_percent;
    bool utilization_valid;

    double temperature_celsius;
    bool temperature_valid;

    uint32_t power_mw;
    bool power_valid;

    uint32_t fan_percent;
    bool fan_valid;

    uint32_t core_clock_mhz;
    bool core_clock_valid;

    uint32_t memory_clock_mhz;
    bool memory_clock_valid;

    GpuMemory memory;

    uint64_t timestamp_ns;
} GpuTelemetry;

#endif
```

Design requirements:

-   Store memory in bytes, not MB or GB.
-   Store power in milliwatts, not floating-point watts.
-   Use explicit validity flags.
-   Never use zero to represent unavailable telemetry.
-   Use monotonic timestamps for sampling.
-   Never assume all vendors support temperature, fan, or power
    monitoring.

A GPU without an accessible fan sensor must report the metric as
unavailable, not `0%`.

### Backend interface

Example `include/gputop/gpu.h`:

``` c
#ifndef GPUTOP_GPU_H
#define GPUTOP_GPU_H

#include <stddef.h>
#include "telemetry.h"

typedef enum {
    GPU_VENDOR_UNKNOWN,
    GPU_VENDOR_NVIDIA,
    GPU_VENDOR_AMD,
    GPU_VENDOR_INTEL
} GpuVendor;

typedef struct {
    char uuid[64];
    char name[128];

    GpuVendor vendor;
    uint32_t index;
} GpuDevice;

typedef struct GpuBackend GpuBackend;

typedef struct {
    int (*initialize)(GpuBackend *backend);

    int (*discover)(
        GpuBackend *backend,
        GpuDevice *devices,
        size_t capacity,
        size_t *count
    );

    int (*read_telemetry)(
        GpuBackend *backend,
        const GpuDevice *device,
        GpuTelemetry *telemetry
    );

    void (*shutdown)(GpuBackend *backend);
} GpuBackendOps;

struct GpuBackend {
    const GpuBackendOps *ops;
    void *context;
};

#endif
```

For production, add a capability descriptor and a well-defined error
model. Avoid relying exclusively on integer return codes.

Keep vendor-specific headers out of public abstraction headers. For
example, include `nvml.h` only in NVIDIA implementation files.

Use stable hardware identifiers such as UUIDs where available. Do not
assume device index, PCI bus index, and UUID are interchangeable.

## 5. C coding standards

### Memory management

-   Every allocation must have a clear owner.
-   Every allocation must have a corresponding cleanup path.
-   Never return pointers to local stack variables.
-   Avoid unnecessary dynamic allocation in the sampling loop.
-   Check every allocation result.
-   Avoid ambiguous ownership between modules.
-   Prefer fixed-size buffers when hardware limits are known.
-   Allocate device and history buffers during initialization and reuse
    them.

Example:

``` c
GpuTelemetry *telemetry = calloc(
    device_count,
    sizeof(*telemetry)
);

if (telemetry == NULL) {
    return GPUTOP_ERROR_MEMORY;
}

/* Application logic */

free(telemetry);
telemetry = NULL;
```

### Error handling

Never silently ignore hardware failures.

``` c
typedef enum {
    GPUTOP_OK = 0,
    GPUTOP_ERROR_INVALID_ARGUMENT,
    GPUTOP_ERROR_MEMORY,
    GPUTOP_ERROR_BACKEND,
    GPUTOP_ERROR_DEVICE_NOT_FOUND,
    GPUTOP_ERROR_PERMISSION,
    GPUTOP_ERROR_UNSUPPORTED,
    GPUTOP_ERROR_IO
} GpuTopError;
```

Distinguish between:

-   **Fatal errors:** the application cannot continue.
-   **Backend errors:** a hardware provider is unavailable.
-   **Device errors:** a particular GPU cannot be queried.
-   **Metric errors:** one sensor is unavailable.

A missing fan sensor must not crash the application.

### Naming conventions

  Element     Convention         Example
  ----------- ------------------ ------------------------
  Variables   snake_case         `device_count`
  Functions   snake_case         `gpu_read_telemetry()`
  Types       PascalCase         `GpuTelemetry`
  Enums       PascalCase         `GpuVendor`
  Constants   UPPER_SNAKE_CASE   `MAX_GPU_DEVICES`
  Macros      UPPER_SNAKE_CASE   `GPUTOP_VERSION`
  Files       snake_case         `nvml_backend.c`

Prefix public symbols with `gputop_` to avoid namespace collisions.

### Header discipline

Every header should:

-   Have include guards.
-   Include only the headers it needs.
-   Avoid defining global variables.
-   Avoid exposing implementation details.
-   Use forward declarations where appropriate.
-   Keep public interfaces small.

### Const correctness

Use `const` wherever a function does not modify data.

``` c
int gpu_read_telemetry(
    GpuBackend *backend,
    const GpuDevice *device,
    GpuTelemetry *output
);
```

## 6. Performance engineering

A GPU monitor should not become another workload competing for GPU
resources.

Initial engineering targets (to be measured and validated):

  Metric                                     Initial target
  ---------------------------------------- ----------------
  CPU usage while idle                             Under 1%
  RAM usage                                     Under 30 MB
  Default sampling interval                         1000 ms
  UI refresh                                         10 FPS
  GPU monitoring overhead                           Minimal
  Idle GPU utilization caused by monitor         Ideally 0%

### Sampling architecture

Separate hardware sampling from terminal rendering.

``` text
                 APPLICATION
                      |
          +-----------+-----------+
          |                       |
      SAMPLER THREAD           UI THREAD
          |                       |
      GPU BACKENDS            READ SNAPSHOT
          |                       |
      READ TELEMETRY          RENDER DASHBOARD
          |                       |
      UPDATE SNAPSHOT         HANDLE INPUT
          |                       |
          +-----------------------+
```

Use:

-   `pthread` for background sampling.
-   `pthread_mutex_t` to protect shared snapshots.
-   `clock_gettime(CLOCK_MONOTONIC, ...)` for sampling intervals.
-   A bounded history buffer for graphs.
-   A configurable sampling interval.

For a small number of GPUs, a mutex-protected snapshot is sufficient. Do
not introduce lock-free programming unless profiling demonstrates a real
bottleneck.

### Avoid these performance mistakes

1.  Polling hardware every frame.
2.  Rebuilding graph history on every render.
3.  Reallocating telemetry structures repeatedly.
4.  Performing filesystem scans on every UI refresh.
5.  Blocking the UI while waiting for slow vendor APIs.
6.  Calling expensive process enumeration unnecessarily.

## 7. GPU backend engineering

  -----------------------------------------------------------------------
  Vendor                  Preferred interface     Considerations
  ----------------------- ----------------------- -----------------------
  NVIDIA                  NVML                    Broad telemetry support

  AMD                     Linux DRM/sysfs         Sensor availability
                                                  varies by GPU and
                                                  driver

  Intel                   Linux DRM/sysfs         Telemetry availability
                                                  varies by hardware
                                                  generation
  -----------------------------------------------------------------------

For NVIDIA, use NVML rather than parsing `nvidia-smi` output.
`nvidia-smi` is a command-line utility, not the right foundation for a
high-quality monitoring engine.

For AMD and Intel, read kernel-exposed telemetry interfaces directly
where possible.

Do not assume AMD and Intel expose identical fields. Use capability
detection and report unsupported metrics honestly.

## 8. Testing and quality assurance

### Required quality gates

1.  **Compiler warnings:**
    `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wstrict-prototypes`
2.  **AddressSanitizer:** detect out-of-bounds access, use-after-free,
    and memory errors.
3.  **UndefinedBehaviorSanitizer:** detect undefined behavior.
4.  **Valgrind:** check memory leaks and invalid memory access.
5.  **Static analysis:** run `clang-tidy` and `cppcheck`.
6.  **Automated tests:** test telemetry parsing, calculations, history
    buffers, and backend failures.

### Important test cases

The application should remain functional when:

-   No GPU is detected.
-   Multiple GPUs are detected.
-   A GPU disappears while monitoring.
-   NVML fails to initialize.
-   A sensor returns invalid data.
-   Permission to read a sensor is denied.
-   The terminal is resized.
-   The terminal is too small.
-   A device reports zero VRAM usage.
-   A device reports unavailable telemetry.

Implement mock GPU backends so most tests can run without physical GPU
hardware.

## 9. Build system

Use CMake rather than manually maintaining compiler commands.

Example `CMakeLists.txt`:

``` cmake
cmake_minimum_required(VERSION 3.20)

project(gputop
    VERSION 0.1.0
    LANGUAGES C
)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(GPUTOP_BUILD_TESTS "Build tests" ON)
option(GPUTOP_ENABLE_ASAN "Enable AddressSanitizer" OFF)

add_executable(gputop
    src/main.c
    src/core/app.c
    src/core/sampler.c
    src/core/history.c
    src/gpu/gpu.c
    src/ui/dashboard.c
    src/utils/time.c
)

target_include_directories(gputop PRIVATE include)

target_compile_options(gputop PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wstrict-prototypes
)

find_package(Threads REQUIRED)
find_package(Curses REQUIRED)

target_link_libraries(gputop PRIVATE
    Threads::Threads
    ${CURSES_LIBRARIES}
)
```

As the project grows, split the executable into CMake libraries:

-   `gputop_core`
-   `gputop_gpu`
-   `gputop_backend_nvidia`
-   `gputop_backend_amd`
-   `gputop_backend_intel`
-   `gputop_ui`

This makes backend-specific dependencies easier to manage.

## 10. Development roadmap

### Phase 1 --- Foundation

-   Initialize the CMake project.
-   Establish coding conventions.
-   Implement error handling.
-   Implement logging.
-   Create GPU abstraction interfaces.

### Phase 2 --- NVIDIA backend

-   Initialize NVML.
-   Discover GPUs.
-   Collect telemetry.
-   Retrieve process information.
-   Handle missing metrics and failures.

### Phase 3 --- Monitoring engine

-   Background sampling.
-   Thread-safe snapshots.
-   Historical data.
-   Resource-efficient polling.

### Phase 4 --- Terminal interface

-   Dashboard.
-   Graphs.
-   Process table.
-   Device switching.
-   Keyboard navigation.

### Phase 5 --- Additional vendors

-   AMD backend.
-   Intel backend.
-   Capability detection.
-   Cross-vendor testing.

### Phase 6 --- Production quality

-   Automated tests.
-   CI pipelines.
-   Documentation.
-   Nix packaging.
-   Release binaries and installation instructions.

## 11. Non-negotiable project rules

  Rule                Requirement
  ------------------- --------------------------------
  Language            Pure C17
  C++                 Not permitted
  Compiler warnings   No new warnings
  Memory              No known leaks
  Error handling      No silently ignored errors
  Hardware access     Through backend interfaces
  UI                  No direct hardware API calls
  Testing             New functionality needs tests
  Dependencies        Minimize external dependencies
  Documentation       Public APIs must be documented
  Security            Never require root by default

Use `.clang-format` and enforce formatting in CI. An LLVM-derived style
with four-space indentation is a reasonable baseline.

## 12. v0.1.0 MVP checklist

-   [ ] NVIDIA GPU discovery
-   [ ] GPU utilization monitoring
-   [ ] VRAM usage monitoring
-   [ ] Temperature monitoring
-   [ ] Power consumption monitoring
-   [ ] Clock speed monitoring
-   [ ] GPU process monitoring
-   [ ] Real-time graphs
-   [ ] Multiple GPU support
-   [ ] Graceful missing-metric handling
-   [ ] Configuration file
-   [ ] Mock backend tests

## Final engineering priorities

1.  **Hardware abstraction from day one.** Even if NVIDIA is the only
    initial backend, do not couple the core to NVML.
2.  **Correct telemetry over pretty graphs.** Accurate units,
    timestamps, capability detection, and failure handling matter more
    than visual polish.
3.  **Testability without hardware.** Mock backends make development and
    CI substantially easier.

The intended result is a Linux-first, C17-native, modular GPU telemetry
engine with a terminal interface.
