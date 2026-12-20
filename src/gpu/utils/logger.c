#include "header/logger.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void gputop_log_error(const char *format, ...)
{
    static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
    static char last_message[160];

    char buffer[160];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);

    pthread_mutex_lock(&mutex);

    // repeated sampler failure shouldnt flood the terminal
    if (strcmp(buffer, last_message) != 0) {
        fprintf(stderr, "gputop: error: %s\n", buffer);
        strcpy(last_message, buffer);
    }

    pthread_mutex_unlock(&mutex);
}