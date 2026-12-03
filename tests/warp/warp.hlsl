// SPDX-License-Identifier: MIT
#define NV_SHADER_EXTN_SLOT u127
#include "nvHLSLExtns.h"

RWByteAddressBuffer output : register(u0);

[numthreads(32, 1, 1)]
void main(uint id : SV_GroupIndex)
{
#if PLAIN
    output.Store(4 * id, id);
#else
    uint lane = NvGetLaneId();
    uint mask = NvBallot(lane == 31);
#if MIXED
    mask ^= NvShfl(lane, 3);
#endif
    output.Store4(16 * id, uint4(lane, mask, NvAny(lane == 0), NvAll(lane < 32)));
#endif
}
