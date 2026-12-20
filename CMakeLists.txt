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

find_package(Threads REQUIRED)

add_library(gputop_gpu STATIC
    src/gpu/gpu.c
    src/gpu/mock_backend.c
    src/utils/logger.c
    src/utils/time.c
)

target_include_directories(gputop_gpu PUBLIC include)

target_compile_options(gputop_gpu PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
    -Wstrict-prototypes
)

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
        target_compile_definitions(gputop_gpu PRIVATE
            GPUTOP_HAS_NVIDIA=1
        )
    else()
        # mock message, obviously for mock
        message(WARNING "NVML not found: building mock backend only")
    endif()
endif()

add_executable(gputop src/main.c)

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

    add_executable(test_mock tests/test_mock.c)
    target_link_libraries(test_mock PRIVATE gputop_gpu)

    # release flags define NDEBUG, which would disable assert-based checks.
    target_compile_options(test_mock PRIVATE -UNDEBUG)

    add_test(NAME mock_backend COMMAND test_mock)
endif()