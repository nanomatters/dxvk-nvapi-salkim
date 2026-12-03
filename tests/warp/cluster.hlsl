// SPDX-License-Identifier: MIT
#define NV_SHADER_EXTN_SLOT u127
#include "nvHLSLExtns.h"

#if HIT
struct HitPayload { uint cluster; };

[shader("closesthit")]
void hit(inout HitPayload payload, BuiltInTriangleIntersectionAttributes attributes)
{
    payload.cluster = NvRtGetClusterID();
}
#else
RaytracingAccelerationStructure scene : register(t0);
RWByteAddressBuffer output : register(u0);

void readClusterIDs()
{
    RayDesc ray = { float3(0, 0, 0), 0.0, float3(0, 0, 1), 1.0 };
    RayQuery<RAY_FLAG_NONE> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, ray);
    while (query.Proceed())
        output.Store(0, NvRtGetCandidateClusterID(query));
    if (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        output.Store(4, NvRtGetCommittedClusterID(query));
}

#if RAYGEN
[shader("raygeneration")]
void raygen() { readClusterIDs(); }
#else
[numthreads(1, 1, 1)]
void main() { readClusterIDs(); }
#endif
#endif
