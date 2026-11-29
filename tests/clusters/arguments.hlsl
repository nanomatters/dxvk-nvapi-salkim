// SPDX-License-Identifier: MIT
RWByteAddressBuffer arguments : register(u0);
cbuffer Parameters : register(b0)
{
    uint2 addressOfClusterReferences;
};

[numthreads(1, 1, 1)]
void main()
{
    // One BLAS referencing two CLAS. The second word is reserved in NVAPI.
    arguments.Store4(0, uint4(2, 0, addressOfClusterReferences));
    arguments.Store(16, 1);
}
