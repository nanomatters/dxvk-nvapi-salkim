// SPDX-License-Identifier: MIT
#pragma once
#include "../../src/interfaces/vkd3d-proton_interfaces.h"
#include <wrl/client.h>
#include <bit>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <cstdio>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
using Inputs = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS;
using Build = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_DESC;
using Address = D3D12_GPU_VIRTUAL_ADDRESS;
using Resource = ComPtr<ID3D12Resource>;

inline void check(long result, const char *operation) {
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

    decltype(&NvAPI_D3D12_GetRaytracingPartitionedTlasIndirectPrebuildInfo) partitionSizes = nullptr;
    decltype(&NvAPI_D3D12_BuildRaytracingPartitionedTlasIndirect) partitionBuild = nullptr;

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
    void init(bool partitioned = false) {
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
        D3D12_DESCRIPTOR_RANGE range = {partitioned ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_UAV,
            1, partitioned ? 1u : 127u, 0, 0};
        params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[3].DescriptorTable = {1, &range};
        D3D12_ROOT_SIGNATURE_DESC rs = {4, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob;
        CHECK(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
        CHECK(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
    }
};

inline Address va(const Resource& resource) { return resource->GetGPUVirtualAddress(); }

int testPartitionedTlas(Context& c, bool supported, bool expectUnavailable);

void buildClusteredPartitions(Context& c, Address blas, Resource& initial, Resource& shifted);
