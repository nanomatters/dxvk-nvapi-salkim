// SPDX-License-Identifier: MIT
#ifdef NV_SHADER_EXTN_SLOT
#include "nvHLSLExtns.h"
#endif

RaytracingAccelerationStructure scene : register(t0);
RWStructuredBuffer<uint> hits : register(u0);
struct Payload { uint id; };

[shader("raygeneration")]
void raygen()
{
    uint index = DispatchRaysIndex().x;
    RayDesc ray;
    ray.Origin = float3(index * 2.0 + 0.25, 0.25, -1.0);
    ray.Direction = float3(0, 0, 1);
    ray.TMin = 0.0;
    ray.TMax = 2.0;
    Payload payload = { 0 };
    TraceRay(scene, RAY_FLAG_FORCE_OPAQUE, 0xff, 0, 0, 0, ray, payload);
    hits[index] = payload.id;
}

[shader("closesthit")]
void hit(inout Payload payload, BuiltInTriangleIntersectionAttributes attrib)
{
#ifdef NV_SHADER_EXTN_SLOT
    payload.id = NvRtGetClusterID();
#else
    payload.id = InstanceID();
#endif
}

[shader("miss")]
void miss(inout Payload payload)
{
    payload.id = 0xffffffff;
}
