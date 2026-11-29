// SPDX-License-Identifier: MIT
RaytracingAccelerationStructure rootScene : register(t0);
RaytracingAccelerationStructure tableScene : register(t1);
RWStructuredBuffer<uint> hits : register(u0);

uint instanceAt(RaytracingAccelerationStructure scene, uint index)
{
    RayDesc ray;
    ray.Origin = float3(index * 2.0 + 0.25, 0.25, -1.0);
    ray.Direction = float3(0, 0, 1);
    ray.TMin = 0;
    ray.TMax = 2;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> query;
    query.TraceRayInline(scene, RAY_FLAG_NONE, 0xff, ray);
    while (query.Proceed()) {}
    return query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? query.CommittedInstanceID() : 0xffffffff;
}

[numthreads(3, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    hits[index] = instanceAt(rootScene, index);
    hits[3 + index] = instanceAt(tableScene, index);
}
