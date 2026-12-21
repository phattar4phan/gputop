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
option(GPUTOP_WITH_NVIDIA "Build NVIDIA NVML backend if found" ON)

if(GPUTOP_ENABLE_ASAN)
    add_compile_options(-fsanitize=address)
    add_link_options(-fsanitize=address)
endif()

find_package(Curses REQUIRED)
find_package(Threads REQUIRED)

add_library(gputop_gpu STATIC
    src/core/config.c
    src/core/history.c
    src/core/sampler.c
    src/gpu/amd/amd_backend.c
    src/gpu/drm_backend.c
    src/gpu/gpu.c
    src/gpu/intel/intel_backend.c
    src/gpu/mock_backend.c
    src/gpu/sysfs_util.c
    src/gpu/utils/logger.c
    src/gpu/utils/time.c
    src/ui/dashboard.c
)

target_include_directories(gputop_gpu PUBLIC include)
target_include_directories(gputop_gpu PRIVATE src/gpu)

# Strict -std=c17 hides POSIX declarations (PATH_MAX, clock_gettime, ...).
target_compile_definitions(gputop_gpu PRIVATE
    _POSIX_C_SOURCE=200809L
    _DEFAULT_SOURCE
)

target_compile_options(gputop_gpu PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
    -Wstrict-prototypes
)

target_link_libraries(gputop_gpu PRIVATE ${CURSES_LIBRARIES})
target_link_libraries(gputop_gpu PUBLIC Threads::Threads)

if(GPUTOP_WITH_NVIDIA)
    find_path(GPUTOP_NVML_INCLUDE_DIR NAMES nvml.h)

    find_library(GPUTOP_NVML_LIBRARY
        NAMES nvidia-ml
        PATHS /run/opengl-driver/lib
    )

    if(GPUTOP_NVML_INCLUDE_DIR AND GPUTOP_NVML_LIBRARY)
        target_sources(gputop_gpu PRIVATE
            src/gpu/nvidia/nvml_backend.c
        )
        target_include_directories(gputop_gpu PRIVATE
            ${GPUTOP_NVML_INCLUDE_DIR}
        )
        target_link_libraries(gputop_gpu PRIVATE
            ${GPUTOP_NVML_LIBRARY}
        )
        # PUBLIC: src/main.c must also see that the backend was compiled in.
        target_compile_definitions(gputop_gpu PUBLIC
            GPUTOP_HAS_NVIDIA=1
        )
    else()
        message(WARNING "NVML not found: building without NVIDIA backend")
    endif()
endif()

add_executable(gputop src/main.c)

target_compile_definitions(gputop PRIVATE
    _POSIX_C_SOURCE=200809L
    _DEFAULT_SOURCE
)

target_compile_options(gputop PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
    -Wstrict-prototypes
)

target_link_libraries(gputop PRIVATE gputop_gpu)

if(GPUTOP_BUILD_TESTS)
    enable_testing()

    foreach(test_name IN ITEMS mock history sampler config fixtures)
        add_executable(test_${test_name} tests/test_${test_name}.c)
        target_link_libraries(test_${test_name} PRIVATE gputop_gpu)

        # Release flags define NDEBUG, which would neuter assert checks.
        target_compile_options(test_${test_name} PRIVATE -UNDEBUG)
        target_compile_definitions(test_${test_name} PRIVATE
            _POSIX_C_SOURCE=200809L
            _DEFAULT_SOURCE
        )

        add_test(NAME ${test_name} COMMAND test_${test_name})
    endforeach()
endif()
