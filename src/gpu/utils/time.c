#include "header/time.h"

#include <time.h>

uint64_t gputop_now_ns(void)
{
    struct timespec timestamp;

    if (clock_gettime(CLOCK_MONOTONIC, &timestamp) != 0) {
        return 0;
    }

    return ((uint64_t)timestamp.tv_sec * 1000000000ULL) +
           (uint64_t)timestamp.tv_nsec;
}