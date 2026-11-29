// SPDX-License-Identifier: MIT
#include "../../src/interfaces/vkd3d-proton_interfaces.h"
#include <wrl/client.h>
#include <bit>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <cstdio>
#include <stdexcept>
#include "trace.h"
#include "pipeline.h"
#include "arguments.h"

using Microsoft::WRL::ComPtr;
using Inputs = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS;
using Build = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_DESC;
using Address = D3D12_GPU_VIRTUAL_ADDRESS;
using Resource = ComPtr<ID3D12Resource>;

static void check(long result, const char *operation) {
    if (result != 0) {
        std::fprintf(stderr, "%s returned %#lx\n", operation, result);
        throw std::runtime_error(operation);
    }
}
#define CHECK(expr) check((expr), #expr)

struct Context {
    ComPtr<ID3D12Device5> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList4> list;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    UINT64 sequence = 0;
    decltype(&NvAPI_D3D12_GetRaytracingMultiIndirectClusterOperationRequirementsInfo) sizes;
    decltype(&NvAPI_D3D12_RaytracingExecuteMultiIndirectClusterOperation) execute;

    Resource buffer(UINT64 size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, const void *data = nullptr) {
        D3D12_HEAP_PROPERTIES props = {};
        props.Type = heap;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (heap == D3D12_HEAP_TYPE_DEFAULT)
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        Resource resource;
        CHECK(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)));
        if (data) {
            void *dst;
            D3D12_RANGE empty = {};
            CHECK(resource->Map(0, &empty, &dst));
            std::memcpy(dst, data, size);
            resource->Unmap(0, nullptr);
        }
        return resource;
    }
    Resource upload(const void *data, UINT64 size) {
        return buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, data);
    }
    Resource scratch(UINT64 size) {
        return buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    Resource as(UINT64 size) {
        return buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    }
    void submit() {
        CHECK(list->Close());
        ID3D12CommandList *lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        CHECK(queue->Signal(fence.Get(), ++sequence));
        CHECK(fence->SetEventOnCompletion(sequence, nullptr));
        CHECK(device->GetDeviceRemovedReason());
        CHECK(allocator->Reset());
        CHECK(list->Reset(allocator.Get(), nullptr));
    }
    void uavBarrier() {
        D3D12_RESOURCE_BARRIER b = {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        list->ResourceBarrier(1, &b);
    }
    void transition(ID3D12Resource *r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER b = {};
        b.Transition = {r, 0, before, after};
        list->ResourceBarrier(1, &b);
    }
    ComPtr<ID3D12PipelineState> pipeline(const void *code, size_t size) {
        ComPtr<ID3D12PipelineState> pipe;
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
        desc.pRootSignature = root.Get();
        desc.CS = {code, size};
        CHECK(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipe)));
        return pipe;
    }
    void init() {
        D3D12_COMMAND_QUEUE_DESC q = {};
        CHECK(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        CHECK(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
        CHECK(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
        CHECK(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        D3D12_ROOT_PARAMETER params[4] = {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[2].Constants.Num32BitValues = 2;
        D3D12_DESCRIPTOR_RANGE nvRange = {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 127, 0, 0};
        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3].DescriptorTable = {1, &nvRange};
        D3D12_ROOT_SIGNATURE_DESC rs = {4, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob;
        CHECK(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        CHECK(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
    }
};

static Address va(const Resource& resource) { return resource->GetGPUVirtualAddress(); }

struct ClusterBuild {
    Build desc = {};
    Resource result, scratch, addresses;
    UINT64 resultBytes;
    ClusterBuild(Context& c, const Inputs& inputs) {
        NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO info = {};
        NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS params = {
            NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER, &inputs, &info};
        CHECK(c.sizes(c.device.Get(), &params));
        resultBytes = info.resultDataMaxSizeInBytes;
        result = c.as(resultBytes);
        if (info.scratchDataSizeInBytes)
            scratch = c.scratch(info.scratchDataSizeInBytes);
        addresses = c.scratch(inputs.maxArgCount * sizeof(Address));
        desc.inputs = inputs;
        desc.batchResultData = va(result);
        desc.batchScratchData = scratch ? va(scratch) : 0;
        desc.destinationAddressArray = {va(addresses), sizeof(Address)};
    }
    void record(Context& c) {
        NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS params = {
            NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS_VER, &desc};
        CHECK(c.execute(c.list.Get(), &params));
    }
};

enum class Source { Vulkan, Upload, Compute, Indirect, Explicit, Templates };

using Triangle = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_CLUSTER_ARGS;

static ClusterBuild instantiateAndMove(Context& c, Inputs limits, const Triangle (&triangles)[2]) {
    using Template = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_TEMPLATE_ARGS;
    static_assert(sizeof(Triangle) == offsetof(Template, instantiationBoundingBoxLimit));
    Template records[2] = {};
    for (unsigned i = 0; i < 2; i++)
        std::memcpy(&records[i], &triangles[i], sizeof(Triangle));
    limits.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLUSTER_TEMPLATES_FROM_TRIANGLES;
    ClusterBuild templates(c, limits);
    auto arguments = c.upload(records, sizeof(records));
    templates.desc.indirectArgArray = {va(arguments), sizeof(Template)};
    templates.record(c);
    c.uavBarrier();

    Address templateAddresses[2] = {};
    auto readback = c.buffer(sizeof(templateAddresses), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    c.transition(templates.addresses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    c.list->CopyBufferRegion(readback.Get(), 0, templates.addresses.Get(), 0, sizeof(templateAddresses));
    c.submit();
    void *mapped;
    CHECK(readback->Map(0, nullptr, &mapped));
    std::memcpy(templateAddresses, mapped, sizeof(templateAddresses));
    readback->Unmap(0, nullptr);
    if (!templateAddresses[0] || !templateAddresses[1] || templateAddresses[0] == templateAddresses[1])
        throw std::runtime_error("invalid template addresses");

    NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS instances[2] = {};
    for (unsigned i = 0; i < 2; i++) {
        instances[i].clusterTemplate = templateAddresses[i];
        instances[i].vertexBuffer = {triangles[i].vertexBuffer, triangles[i].vertexBufferStride};
    }
    arguments = c.upload(instances, sizeof(instances));
    limits.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_INSTANTIATE_CLUSTER_TEMPLATES;
    ClusterBuild instantiated(c, limits);
    instantiated.desc.indirectArgArray = {va(arguments), sizeof(instances[0])};
    instantiated.record(c);
    c.uavBarrier();
    c.transition(instantiated.addresses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    Inputs move = {};
    move.maxArgCount = 2;
    move.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_MOVE_CLUSTER_OBJECT;
    move.movesDesc.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MOVE_TYPE_CLUSTER_LEVEL_ACCELERATION_STRUCTURE;
    move.movesDesc.maxBytesMoved = static_cast<UINT>(instantiated.resultBytes);
    ClusterBuild moved(c, move);
    moved.desc.indirectArgArray = {va(instantiated.addresses), sizeof(Address)};
    moved.record(c);
    c.uavBarrier();
    c.submit();
    return moved;
}

static void nativeBlas(Context& c, const Build& desc) {
    ComPtr<ID3D12DXVKInteropDevice1> interop;
    CHECK(c.device.As(&interop));
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    CHECK(interop->GetVulkanHandles(&instance, &physical, &device));
    auto module = LoadLibraryA("vulkan-1.dll");
    if (!module) throw std::runtime_error("vulkan-1.dll");
    auto get = std::bit_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(module, "vkGetDeviceProcAddr"));
    auto build = get ? reinterpret_cast<PFN_vkCmdBuildClusterAccelerationStructureIndirectNV>(
            get(device, "vkCmdBuildClusterAccelerationStructureIndirectNV")) : nullptr;
    if (!build) throw std::runtime_error("vkCmdBuildClusterAccelerationStructureIndirectNV");
    VkClusterAccelerationStructureClustersBottomLevelInputNV limits = {};
    limits.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_CLUSTERS_BOTTOM_LEVEL_INPUT_NV;
    limits.maxTotalClusterCount = limits.maxClusterCountPerAccelerationStructure = 2;
    VkClusterAccelerationStructureCommandsInfoNV info = {};
    info.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV;
    info.input.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
    info.input.opType = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_CLUSTERS_BOTTOM_LEVEL_NV;
    info.input.opMode = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV;
    info.input.opInput.pClustersBottomLevel = &limits;
    info.input.maxAccelerationStructureCount = desc.inputs.maxArgCount;
    info.scratchData = desc.batchScratchData;
    info.dstImplicitData = desc.batchResultData;
    info.dstAddressesArray = {desc.destinationAddressArray.StartAddress, sizeof(Address), sizeof(Address)};
    info.dstSizesArray.stride = sizeof(UINT);
    info.srcInfosArray = {desc.indirectArgArray.StartAddress, 16, 16};
    VkCommandBuffer cmd;
    CHECK(interop->BeginVkCommandBufferInterop(c.list.Get(), &cmd));
    build(cmd, &info);
    CHECK(interop->EndVkCommandBufferInterop(c.list.Get()));
    FreeLibrary(module);
}

static void tracePipeline(Context& c, const Resource& scene, const Resource& output, bool allowAdditions) {
    D3D12_DXIL_LIBRARY_DESC lib = {{cluster_pipeline, sizeof(cluster_pipeline)}, 0, nullptr};
    D3D12_HIT_GROUP_DESC group = {};
    group.HitGroupExport = L"group";
    group.ClosestHitShaderImport = L"hit";
    D3D12_RAYTRACING_SHADER_CONFIG shaderConfig = {sizeof(UINT), 2 * sizeof(float)};
    D3D12_RAYTRACING_PIPELINE_CONFIG config = {1};
    D3D12_GLOBAL_ROOT_SIGNATURE global = {c.root.Get()};
    D3D12_STATE_OBJECT_CONFIG stateConfig = {D3D12_STATE_OBJECT_FLAG_ALLOW_STATE_OBJECT_ADDITIONS};
    D3D12_STATE_SUBOBJECT parts[] = {
        {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &lib},
        {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &group},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shaderConfig},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &config},
        {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &global},
        {D3D12_STATE_SUBOBJECT_TYPE_STATE_OBJECT_CONFIG, &stateConfig},
    };
    UINT subobjectCount = static_cast<UINT>(std::size(parts)) - (allowAdditions ? 0 : 1);
    D3D12_STATE_OBJECT_DESC desc = {D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE, subobjectCount, parts};
    ComPtr<ID3D12StateObject> state;
    ComPtr<ID3D12StateObjectProperties> properties;
    CHECK(c.device->CreateStateObject(&desc, IID_PPV_ARGS(&state)));
    CHECK(state.As(&properties));

    constexpr UINT stride = D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
    BYTE records[3][stride] = {};
    const wchar_t *names[] = {L"raygen", L"miss", L"group"};
    for (unsigned i = 0; i < std::size(names); i++) {
        auto id = properties->GetShaderIdentifier(names[i]);
        if (!id) throw std::runtime_error("missing shader identifier");
        std::memcpy(records[i], id, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
    }
    auto table = c.upload(records, sizeof(records));
    D3D12_DISPATCH_RAYS_DESC rays = {};
    rays.RayGenerationShaderRecord = {va(table), D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES};
    rays.MissShaderTable = {va(table) + stride, stride, stride};
    rays.HitGroupTable = {va(table) + 2 * stride, stride, stride};
    rays.Width = 2;
    rays.Height = rays.Depth = 1;
    c.list->SetComputeRootSignature(c.root.Get());
    c.list->SetComputeRootShaderResourceView(0, va(scene));
    c.list->SetComputeRootUnorderedAccessView(1, va(output));
    c.list->SetPipelineState1(state.Get());
    c.list->DispatchRays(&rays);
    c.submit();
}

static void run(Context& c, Source source) {
    const float vertices[2][9] = {{0,0,0, 1,0,0, 0,1,0}, {2,0,0, 3,0,0, 2,1,0}};
    const uint32_t indices[] = {0,1,2};
    const UINT ids[] = {17,39};
    auto vb = c.upload(vertices, sizeof(vertices));
    auto ib = c.upload(indices, sizeof(indices));
    Inputs inputs = {};
    inputs.maxArgCount = 2;
    inputs.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES;
    inputs.trianglesDesc = {DXGI_FORMAT_R32G32B32_FLOAT, 0, 1, 1, 3, 2, 6, 0};
    Triangle triangleArgs[2] = {};
    for (unsigned i = 0; i < 2; i++) {
        auto& arg = triangleArgs[i];
        arg.clusterId = ids[i];
        arg.triangleCount = 1;
        arg.vertexCount = 3;
        arg.indexFormat = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INDEX_FORMAT_32BIT;
        arg.indexBuffer = va(ib);
        arg.vertexBuffer = va(vb) + i * sizeof(vertices[0]);
        arg.indexBufferStride = sizeof(UINT);
        arg.vertexBufferStride = 3 * sizeof(float);
    }
    ClusterBuild triangles = source == Source::Templates
            ? instantiateAndMove(c, inputs, triangleArgs) : ClusterBuild(c, inputs);
    Resource args;
    if (source != Source::Templates) {
        args = c.upload(triangleArgs, sizeof(triangleArgs));
        triangles.desc.indirectArgArray = {va(args), sizeof(triangleArgs[0])};
        triangles.record(c);
    }
    c.uavBarrier();
    c.transition(triangles.addresses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    Inputs bottom = {};
    bottom.maxArgCount = 1;
    bottom.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS;
    bottom.clasDesc = {2,2};
    if (source == Source::Explicit)
        bottom.mode = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_EXPLICIT_DESTINATIONS;
    ClusterBuild blas(c, bottom);
    Resource writtenSizes, explicitAddress, indirectPointers;
    Resource blasArgs;
    ComPtr<ID3D12PipelineState> producer;
    Address refs = va(triangles.addresses);
    if (source == Source::Compute || source == Source::Indirect) {
        producer = c.pipeline(cluster_arguments, sizeof(cluster_arguments));
        blasArgs = c.scratch(20);
        c.list->SetComputeRootSignature(c.root.Get());
        c.list->SetPipelineState(producer.Get());
        c.list->SetComputeRootUnorderedAccessView(1, va(blasArgs));
        c.list->SetComputeRoot32BitConstants(2, 2, &refs, 0);
        c.list->Dispatch(1,1,1);
        c.transition(blasArgs.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        blas.desc.indirectArgCount = va(blasArgs) + 16;
    } else if (source == Source::Vulkan) {
        VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV record = {2, sizeof(Address), refs};
        blasArgs = c.upload(&record, sizeof(record));
    } else {
        NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_CLUSTER_ARGS record = {2, 0, refs};
        blasArgs = c.upload(&record, sizeof(record));
    }
    blas.desc.indirectArgArray = {va(blasArgs), 16};
    if (source == Source::Indirect) {
        Address pointers[] = {blas.desc.indirectArgArray.StartAddress, blas.desc.indirectArgCount};
        indirectPointers = c.upload(pointers, sizeof(pointers));
        blas.desc.indirectArgArray.StartAddress = va(indirectPointers);
        blas.desc.indirectArgCount = va(indirectPointers) + sizeof(Address);
        blas.desc.addressResolutionFlags =
                NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_ADDRESS_RESOLUTION_FLAG_INDIRECTED_INDIRECT_ARG_ARRAY |
                NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_ADDRESS_RESOLUTION_FLAG_INDIRECTED_INDIRECT_ARG_COUNT;
    }
    if (source == Source::Explicit) {
        writtenSizes = c.scratch(sizeof(UINT));
        Address dest = va(blas.result);
        explicitAddress = c.upload(&dest, sizeof(dest));
        c.transition(blas.addresses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST);
        c.list->CopyBufferRegion(blas.addresses.Get(), 0, explicitAddress.Get(), 0, sizeof(dest));
        c.transition(blas.addresses.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        blas.desc.batchResultData = 0;
        blas.desc.resultSizeArray = {va(writtenSizes), sizeof(UINT)};
    }
    if (source == Source::Vulkan)
        nativeBlas(c, blas.desc);
    else
        blas.record(c);
    c.uavBarrier();
    c.transition(blas.addresses.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    auto rb = c.buffer(16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    c.list->CopyBufferRegion(rb.Get(), 0, blas.addresses.Get(), 0, 8);
    if (writtenSizes) {
        c.transition(writtenSizes.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        c.list->CopyBufferRegion(rb.Get(), 8, writtenSizes.Get(), 0, sizeof(UINT));
    }
    c.submit();
    void *mapped;
    CHECK(rb->Map(0, nullptr, &mapped));
    D3D12_RAYTRACING_INSTANCE_DESC instance = {};
    std::memcpy(&instance.AccelerationStructure, mapped, sizeof(Address));
    if (writtenSizes) {
        UINT bytes = static_cast<const UINT*>(mapped)[2];
        if (!bytes || bytes > blas.resultBytes) throw std::runtime_error("invalid projected BLAS size");
    }
    rb->Unmap(0, nullptr);
    if (!instance.AccelerationStructure) throw std::runtime_error("empty BLAS address");
    instance.InstanceMask = 0xff;
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1;
    auto instances = c.upload(&instance, sizeof(instance));
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC tlas = {};
    tlas.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    tlas.Inputs.NumDescs = 1;
    tlas.Inputs.InstanceDescs = va(instances);
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    c.device->GetRaytracingAccelerationStructurePrebuildInfo(&tlas.Inputs, &info);
    auto scratch = c.scratch(info.ScratchDataSizeInBytes);
    auto scene = c.as(info.ResultDataMaxSizeInBytes);
    tlas.DestAccelerationStructureData = va(scene);
    tlas.ScratchAccelerationStructureData = va(scratch);
    c.list->BuildRaytracingAccelerationStructure(&tlas, 0, nullptr);
    c.uavBarrier();
    auto trace = c.pipeline(cluster_trace, sizeof(cluster_trace));
    auto output = c.scratch(sizeof(ids));
    c.list->SetComputeRootSignature(c.root.Get());
    c.list->SetPipelineState(trace.Get());
    c.list->SetComputeRootShaderResourceView(0, va(scene));
    c.list->SetComputeRootUnorderedAccessView(1, va(output));
    c.list->Dispatch(1,1,1);
    c.transition(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    c.list->CopyBufferRegion(rb.Get(), 0, output.Get(), 0, sizeof(ids));
    c.submit();
    CHECK(rb->Map(0, nullptr, &mapped));
    UINT actual[2];
    std::memcpy(actual, mapped, sizeof(actual));
    rb->Unmap(0, nullptr);
    const char *names[] = {"Vulkan control", "NVAPI upload", "GPU arguments",
            "Indirect GPU addresses", "Explicit destination and size", "Templates, instantiation and move"};
    std::printf("%s: got %u, %u (expected %u, %u)\n", names[static_cast<unsigned>(source)],
            actual[0], actual[1], ids[0], ids[1]);
    if (std::memcmp(actual, ids, sizeof(ids))) throw std::runtime_error("wrong cluster IDs");

    if (source != Source::Upload) return;
    for (bool allowAdditions : {false, true}) {
        auto rtpsoOutput = c.scratch(sizeof(ids));
        tracePipeline(c, scene, rtpsoOutput, allowAdditions);
        c.transition(rtpsoOutput.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        c.list->CopyBufferRegion(rb.Get(), 0, rtpsoOutput.Get(), 0, sizeof(ids));
        c.submit();
        CHECK(rb->Map(0, nullptr, &mapped));
        std::memcpy(actual, mapped, sizeof(actual));
        rb->Unmap(0, nullptr);
        std::printf("%s: got %u, %u (expected %u, %u)\n",
                allowAdditions ? "Self-linked pipeline" : "Ray tracing pipeline",
                actual[0], actual[1], ids[0], ids[1]);
        if (std::memcmp(actual, ids, sizeof(ids))) throw std::runtime_error("wrong closest-hit cluster IDs");
    }
}

int main(int argc, char **argv) try {
    bool expectUnavailable = argc == 2 && std::strcmp(argv[1], "--expect-unavailable") == 0;
    auto nv = LoadLibraryA(sizeof(void *) == 8 ? "nvapi64.dll" : "nvapi.dll");
    auto query = nv ? std::bit_cast<void *(__cdecl *)(unsigned)>(GetProcAddress(nv, "nvapi_QueryInterface")) : nullptr;
    if (!query) { std::printf("SKIP: nvapi_QueryInterface unavailable, Win32 error %lu\n", GetLastError()); return 77; }
    auto init = reinterpret_cast<decltype(&NvAPI_Initialize)>(query(0x0150e828));
    auto caps = reinterpret_cast<decltype(&NvAPI_D3D12_GetRaytracingCaps)>(query(0x85a6c2a0));
    auto setSlot = reinterpret_cast<decltype(&NvAPI_D3D12_SetNvShaderExtnSlotSpace)>(query(0xac2dfeb5));
    auto setOptions = reinterpret_cast<decltype(&NvAPI_D3D12_SetCreatePipelineStateOptions)>(query(0x5c607a27));
    Context c;
    if (!init || !caps) { std::puts("SKIP: NVAPI initialization or caps entry point unavailable"); return 77; }
    auto status = init();
    if (status != NVAPI_OK) { std::printf("SKIP: NvAPI_Initialize returned %d\n", status); return 77; }
    ComPtr<IDXGIFactory1> factory;
    CHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    for (UINT i = 0;; i++) {
        ComPtr<IDXGIAdapter1> adapter;
        auto hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) { std::puts("SKIP: no NVIDIA D3D12 adapter"); return 77; }
        CHECK(hr);
        DXGI_ADAPTER_DESC1 desc;
        CHECK(adapter->GetDesc1(&desc));
        if (desc.VendorId == 0x10de && SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&c.device))))
            break;
    }
    NVAPI_D3D12_RAYTRACING_CLUSTER_OPERATIONS_CAPS support = {};
    CHECK(caps(c.device.Get(), NVAPI_D3D12_RAYTRACING_CAPS_TYPE_CLUSTER_OPERATIONS, &support, sizeof(support)));
    c.sizes = reinterpret_cast<decltype(c.sizes)>(query(0x5c9163f4));
    if (support != NVAPI_D3D12_RAYTRACING_CLUSTER_OPERATIONS_CAP_STANDARD) {
        if (expectUnavailable && c.sizes) {
            Inputs input = {};
            input.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS;
            input.maxArgCount = 1;
            input.clasDesc = {1, 1};
            NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO sizes = {};
            NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS params = {
                NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER, &input, &sizes};
            if (c.sizes(c.device.Get(), &params) == NVAPI_OK)
                throw std::runtime_error("unavailable cluster operation accepted a size query");
        }
        std::puts("Cluster operations unavailable");
        return expectUnavailable ? 0 : 77;
    }
    if (expectUnavailable) throw std::runtime_error("CLAS advertised when disabled");
    c.execute = reinterpret_cast<decltype(c.execute)>(query(0x67c798af));
    if (!c.sizes || !c.execute || !setSlot || !setOptions) throw std::runtime_error("advertised entry point missing");
    NVAPI_D3D12_SET_CREATE_PIPELINE_STATE_OPTIONS_PARAMS options = {
        NVAPI_D3D12_SET_CREATE_PIPELINE_STATE_OPTIONS_PARAMS_VER, NVAPI_D3D12_PIPELINE_CREATION_STATE_FLAGS_ENABLE_CLUSTER_SUPPORT};
    CHECK(setOptions(c.device.Get(), &options));
    CHECK(setSlot(c.device.Get(), 127, 0));
    c.init();
    NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS invalid = {};
    if (c.sizes(c.device.Get(), &invalid) != NVAPI_INCOMPATIBLE_STRUCT_VERSION)
        throw std::runtime_error("invalid size-query version accepted");
    invalid.version = NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER;
    if (c.sizes(c.device.Get(), &invalid) != NVAPI_INVALID_POINTER)
        throw std::runtime_error("missing size-query input accepted");
    NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS invalidBuild = {
        NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS_VER, nullptr};
    if (c.execute(c.list.Get(), &invalidBuild) != NVAPI_INVALID_POINTER)
        throw std::runtime_error("missing build description accepted");
    Inputs oversize = {};
    oversize.type = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES;
    oversize.maxArgCount = 1;
    oversize.trianglesDesc = {DXGI_FORMAT_R32G32B32_FLOAT, 0, 1, 257, 3, 257, 3, 0};
    NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO sizes = {};
    invalid.pInput = &oversize;
    invalid.pInfo = &sizes;
    if (c.sizes(c.device.Get(), &invalid) != NVAPI_INVALID_ARGUMENT)
        throw std::runtime_error("cluster with more than 256 triangles accepted");
    ComPtr<ID3D12DXVKInteropDevice1> interop;
    if (SUCCEEDED(c.device.As(&interop))) run(c, Source::Vulkan);
    run(c, Source::Upload);
    run(c, Source::Compute);
    run(c, Source::Indirect);
    run(c, Source::Explicit);
    run(c, Source::Templates);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "FAILED: %s\n", e.what());
    return 1;
}
