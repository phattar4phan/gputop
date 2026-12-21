#include "header/config.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(void)
{
    char path[] = "/tmp/gputop_config_XXXXXX";

    GputopConfig config;
    FILE *file;

    int descriptor = mkstemp(path);

    assert(descriptor >= 0);

    file = fdopen(descriptor, "w");
    assert(file != NULL);

    assert(fputs("backend=mock\n"
                 "sample_interval_ms=250\n"
                 "history_capacity=50\n",
                 file) >= 0);

    assert(fclose(file) == 0);

    gputop_config_defaults(&config);

    assert(gputop_config_load_file(path, &config) == GPUTOP_OK);
    assert(strcmp(config.backend, "mock") == 0);
    assert(config.sample_interval_ms == 250);
    assert(config.history_capacity == 50);

    assert(unlink(path) == 0);

    return 0;
}
