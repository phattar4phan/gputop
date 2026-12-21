#include "header/gpu.h"
#include "header/sampler.h"

#include <assert.h>
#include <time.h>

int main(void)
{
    GpuBackend backend = {0};
    GpuSampler *sampler = NULL;

    GpuSnapshot snapshot;
    GpuTelemetry history[16];

    size_t history_count = 0;
    int attempts;

    assert(gputop_mock_backend_create(&backend, NULL) == GPUTOP_OK);
    assert(backend.ops->initialize(&backend) == GPUTOP_OK);

    assert(gputop_sampler_create(&backend, 10, 16, &sampler) == GPUTOP_OK);
    assert(gputop_sampler_start(sampler) == GPUTOP_OK);

    for (attempts = 0; attempts < 200; attempts++) {
        struct timespec delay = {0, 10000000L};

        nanosleep(&delay, NULL);

        assert(gputop_sampler_snapshot_copy(sampler, &snapshot) ==
               GPUTOP_OK);

        if (snapshot.sequence > 0) {
            break;
        }
    }

    assert(snapshot.sequence > 0);
    assert(snapshot.device_count == 1);
    assert(snapshot.states[0] == GPU_DEVICE_READY);
    assert(snapshot.telemetry[0].utilization_valid);

    assert(gputop_sampler_history_snapshot(
               sampler, 0, history, 16, &history_count) == GPUTOP_OK);

    assert(history_count > 0);

    assert(gputop_sampler_stop(sampler) == GPUTOP_OK);
    gputop_sampler_destroy(sampler);
    backend.ops->shutdown(&backend);

    return 0;
}
