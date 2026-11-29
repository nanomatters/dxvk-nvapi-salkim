// SPDX-License-Identifier: MIT
#include "context.h"
#include "partitioned_trace.h"
#include <algorithm>
#include <array>

using Execute = decltype(&NvAPI_D3D12_BuildRaytracingPartitionedTlasIndirect);
using Desc = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_DESC;
using Op = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP;
using Ids = std::array<UINT, 3>;
constexpr UINT miss = UINT32_MAX;

static Resource buildBuffer(Context& c, UINT64 size, D3D12_RESOURCE_STATES state) {
    // Give validation distinct backing buffers for AS and scratch. It checks
    // the entire Vulkan buffer when it cannot infer a suballocation's extent.
    return c.buffer(std::max<UINT64>(size, 4u << 20), D3D12_HEAP_TYPE_DEFAULT, state);
}

static Resource triangle(Context& c) {
    const float vertices[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    auto input = c.upload(vertices, sizeof(vertices));
    D3D12_RAYTRACING_GEOMETRY_DESC geom{};
    geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    geom.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    geom.Triangles.VertexBuffer = {va(input), 3 * sizeof(float)};
    geom.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    geom.Triangles.VertexCount = 3;
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build{};
    build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    build.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    build.Inputs.NumDescs = 1;
    build.Inputs.pGeometryDescs = &geom;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes{};
    c.device->GetRaytracingAccelerationStructurePrebuildInfo(&build.Inputs, &sizes);
    auto result = buildBuffer(c, sizes.ResultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    auto scratch = buildBuffer(c, sizes.ScratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    build.DestAccelerationStructureData = va(result);
    build.ScratchAccelerationStructureData = va(scratch);
    c.list->BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    c.uavBarrier();
    c.submit();
    return result;
}

static void record(Context& c, Execute execute, Desc& desc, const Op *ops, UINT count) {
    auto src = c.upload(ops, sizeof(*ops) * count);
    auto srcCount = c.upload(&count, sizeof(count));
    const auto countOffset = sizeof(*ops) * count;
    auto records = c.buffer(countOffset + sizeof(count), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    c.list->CopyBufferRegion(records.Get(), 0, src.Get(), 0, countOffset);
    c.list->CopyBufferRegion(records.Get(), countOffset, srcCount.Get(), 0, sizeof(count));
    c.transition(records.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    desc.indirectOps = va(records);
    desc.indirectOpCount = va(records) + countOffset;
    NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS params{NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS_VER, &desc};
    ++desc.indirectOpCount;
    if (execute(c.list.Get(), &params) != NVAPI_INVALID_ARGUMENT)
        throw std::runtime_error("misaligned PTLAS count address accepted");
    --desc.indirectOpCount;
    CHECK(execute(c.list.Get(), &params));
    c.uavBarrier();
    c.submit();
}

static void trace(Context& c, ID3D12PipelineState* pipeline, ID3D12DescriptorHeap* heap,
        Address scene, D3D12_GPU_DESCRIPTOR_HANDLE gpu, UINT slot, const Ids& expected) {
    gpu.ptr += slot * c.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto output = c.scratch(2 * sizeof(Ids));
    auto rb = c.buffer(2 * sizeof(Ids), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    c.list->SetComputeRootSignature(c.root.Get());
    c.list->SetPipelineState(pipeline);
    c.list->SetDescriptorHeaps(1, &heap);
    c.list->SetComputeRootShaderResourceView(0, scene);
    c.list->SetComputeRootUnorderedAccessView(1, va(output));
    c.list->SetComputeRootDescriptorTable(3, gpu);
    c.list->Dispatch(1, 1, 1);
    c.transition(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    c.list->CopyBufferRegion(rb.Get(), 0, output.Get(), 0, 2 * sizeof(Ids));
    c.submit();
    Ids values[2];
    void *ptr;
    CHECK(rb->Map(0, nullptr, &ptr));
    std::memcpy(values, ptr, sizeof(values));
    rb->Unmap(0, nullptr);
    std::printf("PTLAS root [%u %u %u], table [%u %u %u], expected [%u %u %u]\n",
            values[0][0], values[0][1], values[0][2], values[1][0], values[1][1], values[1][2],
            expected[0], expected[1], expected[2]);
    if (values[0] != expected || values[1] != expected)
        throw std::runtime_error("partitioned TLAS traversal returned the wrong instances");
}

int testPartitionedTlas(Context& c, bool supported, bool expectUnavailable) {
    auto sizes = c.partitionSizes;
    auto execute = c.partitionBuild;
    if (!sizes || !execute) {
        if (supported) throw std::runtime_error("advertised PTLAS entry points missing");
        return expectUnavailable ? 0 : 77;
    }
    c.init(true);
    Desc desc{};
    desc.inputs.flags = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_FLAG_ENABLE_PARTITION_TRANSLATION;
    desc.inputs.instanceCount = 2;
    desc.inputs.partitionCount = 2;
    desc.inputs.maxInstancePerPartitionCount = 1;
    desc.inputs.maxInstanceInGlobalPartitionCount = 1;
    NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO info{};
    NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS query{
        NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS_VER, &desc.inputs, &info};
    NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS build{
        NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS_VER, &desc};
    if (!supported) {
        if (sizes(c.device.Get(), &query) != NVAPI_NOT_SUPPORTED || execute(c.list.Get(), &build) != NVAPI_NOT_SUPPORTED)
            throw std::runtime_error("unsupported device accepted a PTLAS operation");
        std::puts("PTLAS unavailable");
        return expectUnavailable ? 0 : 77;
    }
    if (expectUnavailable) throw std::runtime_error("PTLAS advertised when disabled");
    --query.version;
    if (sizes(c.device.Get(), &query) != NVAPI_INCOMPATIBLE_STRUCT_VERSION)
        throw std::runtime_error("invalid PTLAS size-query version accepted");
    ++query.version;
    desc.inputs.partitionCount = UINT32_MAX;
    if (sizes(c.device.Get(), &query) != NVAPI_INVALID_ARGUMENT)
        throw std::runtime_error("invalid partition count accepted");
    desc.inputs.partitionCount = 2;
    CHECK(sizes(c.device.Get(), &query));
    if (!info.resultDataMaxSizeInBytes || !info.scratchDataSizeInBytes || execute(c.list.Get(), &build) != NVAPI_INVALID_ARGUMENT)
        throw std::runtime_error("invalid PTLAS size or empty build accepted");

    auto blas = triangle(c);
    constexpr UINT offset = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT;
    auto a = buildBuffer(c, info.resultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    auto b = buildBuffer(c, info.resultDataMaxSizeInBytes + offset, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    auto scratch = buildBuffer(c, info.scratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto pipeline = c.pipeline(ptlas_trace, sizeof(ptlas_trace));
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    ComPtr<ID3D12DescriptorHeap> heap;
    CHECK(c.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)));
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
#if defined(_MSC_VER) || !defined(_WIN32)
    cpu = heap->GetCPUDescriptorHandleForHeapStart();
    gpu = heap->GetGPUDescriptorHandleForHeapStart();
#else
    heap->GetCPUDescriptorHandleForHeapStart(&cpu);
    heap->GetGPUDescriptorHandleForHeapStart(&gpu);
#endif
    for (Address address : {va(a), va(b), va(b) + offset}) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.RaytracingAccelerationStructure.Location = address;
        c.device->CreateShaderResourceView(nullptr, &srv, cpu);
        cpu.ptr += c.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_INSTANCE instances[2]{};
    for (UINT i = 0; i < 2; ++i) {
        auto& v = instances[i];
        v.transform[0][0] = v.transform[1][1] = v.transform[2][2] = 1.0f;
        v.transform[0][3] = 2.0f * i;
        v.instanceID = i ? 39 : 17;
        v.instanceMask = 0xff;
        v.instanceIndex = v.partitionIndex = i;
        v.accelerationStructure = va(blas);
    }
    auto args = c.upload(instances, sizeof(instances));
    using Translation = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_PARTITION;
    Translation origins[2] = {{0, {0, 0, 0}}, {1, {0, 0, 0}}};
    auto partitions = c.upload(origins, sizeof(origins));
    Op initial[] = {
        {NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_INSTANCE, 2, {va(args), sizeof(instances[0])}},
        {NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION, 2, {va(partitions), sizeof(Translation)}}};
    desc.destAccelerationStructureData = va(a);
    desc.scratchAccelerationStructureData = va(scratch);
    record(c, execute, desc, initial, 2);
    trace(c, pipeline.Get(), heap.Get(), va(a), gpu, 0, {17, 39, miss});

    Translation move{0, {4, 0, 0}};
    auto shifted = c.upload(&move, sizeof(move));
    Op translate{NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION, 1, {va(shifted), sizeof(move)}};
    desc.srcAccelerationStructureData = va(a);
    desc.destAccelerationStructureData = va(b);
    record(c, execute, desc, &translate, 1);
    trace(c, pipeline.Get(), heap.Get(), va(b), gpu, 1, {miss, 39, 17});
    trace(c, pipeline.Get(), heap.Get(), va(a), gpu, 0, {17, 39, miss});

    NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_UPDATE_INSTANCE disable{};
    disable.instanceIndex = 1;
    auto update = c.upload(&disable, sizeof(disable));
    Op op{NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_UPDATE_INSTANCE, 1, {va(update), sizeof(disable)}};
    desc.srcAccelerationStructureData = va(b);
    record(c, execute, desc, &op, 1);
    trace(c, pipeline.Get(), heap.Get(), va(b), gpu, 1, {miss, miss, 17});

    // Move the surviving instance back to its original position while writing
    // the result one alignment unit past its source in the same allocation.
    desc.destAccelerationStructureData = va(b) + offset;
    Op restore{NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION, 1, {va(partitions), sizeof(Translation)}};
    record(c, execute, desc, &restore, 1);
    trace(c, pipeline.Get(), heap.Get(), va(b) + offset, gpu, 2, {17, miss, miss});

    // An instance assigned to the global partition stays put when a local
    // partition moves. Exercise the reverse overlap while adding it back.
    instances[1].partitionIndex = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_PARTITION_INDEX_GLOBAL_PARTITION;
    auto global = c.upload(&instances[1], sizeof(instances[1]));
    Op writeGlobal{NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_INSTANCE, 1, {va(global), sizeof(instances[1])}};
    desc.srcAccelerationStructureData = va(b) + offset;
    desc.destAccelerationStructureData = va(b);
    record(c, execute, desc, &writeGlobal, 1);
    trace(c, pipeline.Get(), heap.Get(), va(b), gpu, 1, {17, 39, miss});
    desc.srcAccelerationStructureData = va(b);
    record(c, execute, desc, &translate, 1);
    trace(c, pipeline.Get(), heap.Get(), va(b), gpu, 1, {miss, 39, 17});
    return 0;
}

void buildClusteredPartitions(Context& c, Address blas, Resource& initial, Resource& shifted) {
    Desc desc{};
    desc.inputs.flags = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_FLAG_ENABLE_PARTITION_TRANSLATION;
    desc.inputs.instanceCount = desc.inputs.partitionCount = desc.inputs.maxInstancePerPartitionCount = 1;
    NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO info{};
    NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS query{
        NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS_VER, &desc.inputs, &info};
    CHECK(c.partitionSizes(c.device.Get(), &query));
    initial = buildBuffer(c, info.resultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    shifted = buildBuffer(c, info.resultDataMaxSizeInBytes, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    auto scratch = buildBuffer(c, info.scratchDataSizeInBytes, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_INSTANCE instance{};
    instance.transform[0][0] = instance.transform[1][1] = instance.transform[2][2] = 1;
    instance.instanceID = 7;
    instance.instanceMask = 0xff;
    instance.accelerationStructure = blas;
    auto arg = c.upload(&instance, sizeof(instance));
    using Translation = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_PARTITION;
    Translation origins[] = {{0, {0, 0, 0}}, {0, {2, 0, 0}}};
    auto partitions = c.upload(origins, sizeof(origins));
    Op ops[] = {
        {NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_INSTANCE, 1, {va(arg), sizeof(instance)}},
        {NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION, 1, {va(partitions), sizeof(Translation)}}};
    desc.scratchAccelerationStructureData = va(scratch);
    desc.destAccelerationStructureData = va(initial);
    record(c, c.partitionBuild, desc, ops, 2);

    desc.srcAccelerationStructureData = va(initial);
    desc.destAccelerationStructureData = va(shifted);
    Op move{NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION, 1,
            {va(partitions) + sizeof(Translation), sizeof(Translation)}};
    record(c, c.partitionBuild, desc, &move, 1);
}
