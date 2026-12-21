#include "header/gpu.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    GpuBackend backend = {0};
    GpuDevice devices[GPUTOP_MAX_DEVICES];
    GpuTelemetry telemetry;
    GpuProcessInfo processes[GPUTOP_MAX_PROCESSES];
    GpuCapabilities capabilities;

    size_t device_count = 0;
    size_t process_count = 0;

    assert(gputop_mock_backend_create(&backend, NULL) == GPUTOP_OK);

    assert(backend.ops->read_telemetry(
               &backend, &devices[0], &telemetry) ==
           GPUTOP_ERROR_NOT_INITIALIZED);

    assert(backend.ops->initialize(&backend) == GPUTOP_OK);

    assert(backend.ops->discover(
               &backend,
               devices,
               GPUTOP_MAX_DEVICES,
               &device_count) == GPUTOP_OK);

    assert(device_count == 1);
    assert(strcmp(devices[0].uuid, "mock-gpu-0") == 0);

    assert(backend.ops->get_capabilities(
               &backend,
               &devices[0],
               &capabilities) == GPUTOP_OK);

    assert(capabilities.utilization);
    assert(!capabilities.fan);

    assert(backend.ops->read_telemetry(
               &backend,
               &devices[0],
               &telemetry) == GPUTOP_OK);

    assert(telemetry.utilization_valid);
    assert(telemetry.temperature_valid);
    assert(!telemetry.fan_valid);
    assert(!telemetry.fan_rpm_valid);
    assert(telemetry.memory.valid);
    assert(telemetry.memory.total_bytes >
           telemetry.memory.used_bytes);

    assert(backend.ops->read_processes(
               &backend,
               &devices[0],
               processes,
               GPUTOP_MAX_PROCESSES,
               &process_count) == GPUTOP_OK);

    assert(process_count == 1);
    assert(processes[0].pid == 4242);

    backend.ops->shutdown(&backend);
    assert(backend.context == NULL);

    // vanish after first telemetry read
    assert(gputop_mock_backend_create_ex(
               &backend, NULL, GPU_MOCK_VANISH) == GPUTOP_OK);

    assert(backend.ops->initialize(&backend) == GPUTOP_OK);

    assert(backend.ops->discover(
               &backend,
               devices,
               GPUTOP_MAX_DEVICES,
               &device_count) == GPUTOP_OK);

    assert(backend.ops->read_telemetry(
               &backend,
               &devices[0],
               &telemetry) == GPUTOP_OK);

    assert(backend.ops->read_telemetry(
               &backend,
               &devices[0],
               &telemetry) == GPUTOP_ERROR_DEVICE_LOST);

    backend.ops->shutdown(&backend);

    return 0;
}