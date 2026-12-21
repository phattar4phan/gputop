#include "header/history.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    GpuHistory history;
    GpuTelemetry sample;
    GpuTelemetry output;
    uint64_t i;

    assert(gputop_history_init(&history, 3) == GPUTOP_OK);

    for (i = 0; i < 5; i++) {
        memset(&sample, 0, sizeof(sample));
        sample.timestamp_ns = i;
        assert(gputop_history_push(&history, &sample) == GPUTOP_OK);
    }

    assert(history.count == 3);

    assert(gputop_history_get(&history, 0, &output) == GPUTOP_OK);
    assert(output.timestamp_ns == 2);

    assert(gputop_history_get(&history, 2, &output) == GPUTOP_OK);
    assert(output.timestamp_ns == 4);

    assert(gputop_history_get(&history, 3, &output) ==
           GPUTOP_ERROR_INVALID_ARGUMENT);

    gputop_history_destroy(&history);

    return 0;
}
