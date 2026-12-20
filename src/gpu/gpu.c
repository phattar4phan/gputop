#include "header/error.h"

const char *gputop_strerror(GpuTopError error)
{
    switch (error) {
    case GPUTOP_OK:
        return "success";
    case GPUTOP_ERROR_INVALID_ARGUMENT:
        return "invalid argument";
    case GPUTOP_ERROR_MEMORY:
        return "out of memory";
    case GPUTOP_ERROR_BACKEND:
        return "backend error";
    case GPUTOP_ERROR_BACKEND_UNAVAILABLE:
        return "backend unavailable";
    case GPUTOP_ERROR_NOT_INITIALIZED:
        return "not initialized";
    case GPUTOP_ERROR_DEVICE_NOT_FOUND:
        return "device not found";
    case GPUTOP_ERROR_DEVICE_LOST:
        return "device lost";
    case GPUTOP_ERROR_PERMISSION:
        return "permission denied";
    case GPUTOP_ERROR_UNSUPPORTED:
        return "unsupported";
    case GPUTOP_ERROR_IO:
        return "I/O error";
    }

    return "unknown error";
}