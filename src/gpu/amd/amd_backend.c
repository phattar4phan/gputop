#include "drm_backend.h"

GpuTopError gputop_amd_backend_create(
    GpuBackend *backend,
    const GpuBackendOptions *options)
{
    return gputop_drm_backend_create(backend, options, GPUTOP_DRM_AMD);
}
