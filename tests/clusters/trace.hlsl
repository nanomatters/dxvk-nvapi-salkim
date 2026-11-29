// SPDX-License-Identifier: MIT
#define NV_SHADER_EXTN_SLOT u127
#include "nvHLSLExtns.h"

RaytracingAccelerationStructure scene : register(t0);
RWStructuredBuffer<uint> hits : register(u0);

[numthreads(2, 1, 1)]
void main(uint id : SV_GroupIndex)
{
    RayDesc ray;
    ray.Origin = float3(id * 2.0 + 0.25, 0.25, -1.0);
    ray.Direction = float3(0, 0, 1);
    ray.TMin = 0.0;
    ray.TMax = 2.0;
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, ray);
    uint candidate = 0xffffffff;
    while (query.Proceed())
    {
        if (query.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            candidate = NvRtGetCandidateClusterID(query);
            query.CommitNonOpaqueTriangleHit();
        }
    }
    uint committed = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT
            ? NvRtGetCommittedClusterID(query) : 0xffffffff;
    hits[id] = committed == candidate ? committed : 0xffffffff;
}
