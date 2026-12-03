/*
 * Copyright (c) 2021 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License, version 2.1, as published by the Free Software Foundation.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this program. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "../nvapi_private.h"

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wnon-virtual-dtor"
#endif // defined(__GNUC__) || defined(__clang__)

enum D3D12_VK_EXTENSION : uint32_t {
    D3D12_VK_OPACITY_MICROMAP = 0x0,
    D3D12_VK_NVX_BINARY_IMPORT = 0x1,
    D3D12_VK_NVX_IMAGE_VIEW_HANDLE = 0x2,
    D3D12_VK_NV_LOW_LATENCY_2 = 0x3,
    D3D12_VK_NV_OPTICAL_FLOW = 0x4
};

typedef enum D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAG {
    D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAGS_NONE = 0x0,
    D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAGS_ENABLE_OMM_SUPPORT = 0x1,
    D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAGS_ENABLE_CLUSTER_SUPPORT = 0x4,
    D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAGS_ENABLE_SPHERE_SUPPORT = 0x8,
    D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAGS_ENABLE_LSS_SUPPORT = 0x10
} D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAG;

static const auto D3D12_VK_EXT_RAYTRACING_GEOMETRY_TYPE_SPHERES_NVAPI = static_cast<D3D12_RAYTRACING_GEOMETRY_TYPE>(0x10de0004);
static const auto D3D12_VK_EXT_RAYTRACING_GEOMETRY_TYPE_LSS_NVAPI = static_cast<D3D12_RAYTRACING_GEOMETRY_TYPE>(0x10de0005);

enum D3D12_OUT_OF_BAND_CQ_TYPE : uint32_t {
    D3D_OUT_OF_BAND_RENDER = 0x0,
    D3D_OUT_OF_BAND_PRESENT = 0x1
};

struct D3D12_CUBIN_DATA_HANDLE {
    VkCuFunctionNVX vkCuFunction;
    VkCuModuleNVX vkCuModule;
    UINT32 blockX;
    UINT32 blockY;
    UINT32 blockZ;
};

typedef struct D3D12_UAV_INFO {
    UINT32 version;
    UINT32 surfaceHandle;
    UINT64 gpuVAStart;
    UINT64 gpuVASize;
} D3D12_UAV_INFO;

typedef struct D3D12_CREATE_CUBIN_SHADER_PARAMS {
    void* pNext;
    const void* pCubin;
    UINT32 size;
    UINT32 blockX;
    UINT32 blockY;
    UINT32 blockZ;
    UINT32 dynSharedMemBytes;
    const char* pShaderName;
    UINT32 flags;
    D3D12_CUBIN_DATA_HANDLE* hShader;
} D3D12_CREATE_CUBIN_SHADER_PARAMS;

typedef struct D3D12_GET_CUDA_MERGED_TEXTURE_SAMPLER_OBJECT_PARAMS {
    void* pNext;
    SIZE_T texDesc;
    SIZE_T smpDesc;
    UINT64 textureHandle;
} D3D12_GET_CUDA_MERGED_TEXTURE_SAMPLER_OBJECT_PARAMS;

typedef enum D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_TYPE {
    D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_SURFACE = 0,
    D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_TEXTURE = 1,
    D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_SAMPLER = 2,
} D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_TYPE;

typedef struct D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_PARAMS {
    void* pNext;
    D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_TYPE type;
    SIZE_T desc;
    UINT64 handle;
} D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_PARAMS;

typedef enum D3D12_AGS_EXTENSION {
    D3D12_AGS_EXTENSION_INTRINSICS_16 = 0,
    D3D12_AGS_EXTENSION_INTRINSICS_17,
    D3D12_AGS_EXTENSION_USER_MARKERS,
    D3D12_AGS_EXTENSION_APP_REGISTRATION,
    D3D12_AGS_EXTENSION_UAV_BIND_SLOT,
    D3D12_AGS_EXTENSION_INTRINSICS_19,
    D3D12_AGS_EXTENSION_BASE_VERTEX,
    D3D12_AGS_EXTENSION_BASE_INSTANCE,
    D3D12_AGS_EXTENSION_GET_WAVE_SIZE,
    D3D12_AGS_EXTENSION_FLOAT_CONVERSION,
    D3D12_AGS_EXTENSION_READ_LANE_AT,
    D3D12_AGS_EXTENSION_RAY_HIT_TOKEN,
    D3D12_AGS_EXTENSION_SHADER_TOKEN,

    D3D12_AGS_EXTENSION_WMMA_FP8 = 100,
    D3D12_AGS_EXTENSION_WMMA_FP8_NATIVE
} D3D12_AGS_EXTENSION;

MIDL_INTERFACE("11ea7a1a-0f6a-49bf-b612-3e30f8e201dd")
ID3D12DeviceExt : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanHandles(
        VkInstance * vk_instance,
        VkPhysicalDevice * vk_physical_device,
        VkDevice * vk_device) = 0;

    virtual BOOL STDMETHODCALLTYPE GetExtensionSupport(
        D3D12_VK_EXTENSION extension) = 0;

    virtual HRESULT STDMETHODCALLTYPE CreateCubinComputeShaderWithName(
        const void* cubin_data,
        UINT32 cubin_size,
        UINT32 block_x,
        UINT32 block_y,
        UINT32 block_z,
        const char* shader_name,
        D3D12_CUBIN_DATA_HANDLE** handle) = 0;

    virtual HRESULT STDMETHODCALLTYPE DestroyCubinComputeShader(
        D3D12_CUBIN_DATA_HANDLE * handle) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetCudaTextureObject(
        D3D12_CPU_DESCRIPTOR_HANDLE srv_handle,
        D3D12_CPU_DESCRIPTOR_HANDLE sampler_handle,
        UINT32 * cuda_texture_handle) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetCudaSurfaceObject(
        D3D12_CPU_DESCRIPTOR_HANDLE uav_handle,
        UINT32 * cuda_surface_handle) = 0;

    virtual HRESULT STDMETHODCALLTYPE CaptureUAVInfo(
        D3D12_UAV_INFO * uav_info) = 0;
};

MIDL_INTERFACE("099a73fd-2199-4f45-bf48-0eb86f6fdb65")
ID3D12DeviceExt1 : public ID3D12DeviceExt {
    virtual HRESULT CreateResourceFromBorrowedHandle(const D3D12_RESOURCE_DESC1* desc, UINT64 vk_handle, ID3D12Resource** resource) = 0;
    virtual HRESULT GetVulkanQueueInfoEx(ID3D12CommandQueue * queue, VkQueue * vk_queue, UINT32 * vk_queue_index, UINT32 * vk_queue_flags, UINT32 * vk_queue_family) = 0;
};

MIDL_INTERFACE("e859c4ac-ba8f-41c4-8eac-1137fde6158d")
ID3D12DeviceExt2 : public ID3D12DeviceExt1 {
    virtual BOOL SupportsCubin64bit() = 0;
    virtual HRESULT CreateCubinComputeShaderExV2(D3D12_CREATE_CUBIN_SHADER_PARAMS * params) = 0;
    virtual HRESULT GetCudaMergedTextureSamplerObject(D3D12_GET_CUDA_MERGED_TEXTURE_SAMPLER_OBJECT_PARAMS * params) = 0;
    virtual HRESULT GetCudaIndependentDescriptorObject(D3D12_GET_CUDA_INDEPENDENT_DESCRIPTOR_OBJECT_PARAMS * params) = 0;
};

MIDL_INTERFACE("3aefa75c-c9f3-4b7f-a180-5df695d083bf")
ID3D12DeviceExt3 : public ID3D12DeviceExt2 {
    virtual BOOL SupportsAGSExtension(D3D12_AGS_EXTENSION agsExtension) = 0;
    virtual HRESULT SetAGSUAVSlot(UINT uavSlot) = 0;
};

MIDL_INTERFACE("a91b5617-a06a-4d6f-b437-03ebbef91415")
ID3D12DeviceExt4 : public ID3D12DeviceExt3 {
    virtual BOOL STDMETHODCALLTYPE IsNvShaderExtnOpCodeSupported(UINT32 op_code) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetNvShaderExtnSlotSpace(UINT32 uav_slot, UINT32 uav_space, BOOL local_thread) = 0;
};

MIDL_INTERFACE("e51323f6-3541-4ddf-894d-8a8c70e3e427")
ID3D12DeviceExt5 : public ID3D12DeviceExt4 {
    virtual BOOL STDMETHODCALLTYPE SetCreatePipelineStateFlagsNVAPI(D3D12_VK_EXT_PIPELINE_CREATION_STATE_FLAG pipeline_state_flags) = 0;
};

MIDL_INTERFACE("4eb14a2b-be9c-4516-8573-b6e8456e2b69")
ID3D12NvShaderPipelineDevice : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateComputePipelineStateWithSlot(const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
        UINT slot, UINT space, ID3D12PipelineState** pipelineState) = 0;
};

MIDL_INTERFACE("ca8add36-e907-44cd-ac4f-b56f4c726637")
ID3D12NvShaderPipelineDevice1 : public ID3D12NvShaderPipelineDevice {
    virtual HRESULT STDMETHODCALLTYPE SetWarpShaderSlot(UINT slot, UINT space, BOOL localThread) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateComputePipelineStateWithWarpSlot(const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
        UINT slot, UINT space, ID3D12PipelineState** pipelineState) = 0;
};

MIDL_INTERFACE("85194de3-3e52-4832-bb7e-5e14d25dd506")
ID3D12NvShaderDefaultDevice : public IUnknown {
    virtual BOOL STDMETHODCALLTYPE IsShaderOpCodeSupported(UINT opcode) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShaderSlot(UINT slot, UINT space, BOOL localThread) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateComputePipelineStateWithSlot(const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,
        UINT slot, UINT space, ID3D12PipelineState** pipelineState) = 0;
};

MIDL_INTERFACE("6ee5782a-65db-4f4e-b1ed-5262273f7e42")
ID3D12PartitionedTlasDevice : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetPartitionedTlasSizes(const VkPartitionedAccelerationStructureInstancesInputNV *input, UINT64 *resultSize, UINT64 *scratchSize) = 0;
};

MIDL_INTERFACE("dd310f2d-650e-4ff9-b8bd-4a3e52962cc5")
ID3D12ClusterDevice : public ID3D12DeviceExt5 {
    virtual HRESULT STDMETHODCALLTYPE GetNvapiClusterRequirements(const VkClusterAccelerationStructureInputInfoNV *input, UINT64 *resultSize, UINT64 *scratchSize) = 0;
};

MIDL_INTERFACE("39da4e09-bd1c-4198-9fae-86bbe3be41fd")
ID3D12DXVKInteropDevice : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetDXGIAdapter(
        REFIID iid,
        void** object) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetInstanceExtensions(
        UINT * extensionCount,
        const char** extensions) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetDeviceExtensions(
        UINT * extensionCount,
        const char** extensions) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetDeviceFeatures(
        const VkPhysicalDeviceFeatures2** features) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetVulkanHandles(
        VkInstance * vk_instance,
        VkPhysicalDevice * vk_physical_device,
        VkDevice * vk_device) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetVulkanQueueInfo(
        ID3D12CommandQueue * queue,
        VkQueue * vkQueue,
        UINT32 * vkFamily) = 0;

    virtual void STDMETHODCALLTYPE GetVulkanImageLayout(
        ID3D12Resource * resource,
        D3D12_RESOURCE_STATES state,
        VkImageLayout * layout) = 0;

    virtual HRESULT STDMETHODCALLTYPE GetVulkanResourceInfo(
        ID3D12Resource * resource,
        UINT64 * handle,
        UINT64 * offset) = 0;

    virtual HRESULT STDMETHODCALLTYPE LockCommandQueue(
        ID3D12CommandQueue * queue) = 0;

    virtual HRESULT STDMETHODCALLTYPE UnlockCommandQueue(
        ID3D12CommandQueue * queue) = 0;
};

MIDL_INTERFACE("902d8115-59eb-4406-9518-fe00f991ee65")
ID3D12DXVKInteropDevice1 : public ID3D12DXVKInteropDevice {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanResourceInfo1(
        ID3D12Resource * resource,
        UINT64 * vk_handle,
        UINT64 * buffer_offset,
        VkFormat * format) = 0;

    virtual HRESULT STDMETHODCALLTYPE CreateInteropCommandQueue(
        const D3D12_COMMAND_QUEUE_DESC* pDesc,
        UINT32 vk_queue_family_index,
        ID3D12CommandQueue** ppQueue) = 0;

    virtual HRESULT STDMETHODCALLTYPE CreateInteropCommandAllocator(
        D3D12_COMMAND_LIST_TYPE type,
        UINT32 vk_queue_family_index,
        ID3D12CommandAllocator * *ppAllocator) = 0;

    virtual HRESULT STDMETHODCALLTYPE BeginVkCommandBufferInterop(
        ID3D12CommandList * pCmdList,
        VkCommandBuffer * pCommandBuffer) = 0;

    virtual HRESULT STDMETHODCALLTYPE EndVkCommandBufferInterop(
        ID3D12CommandList * pCmdList) = 0;
};

MIDL_INTERFACE("90ecf26e-b212-43f5-b62a-825ad7b1385e")
ID3D12DXVKInteropDevice2 : public ID3D12DXVKInteropDevice1 {
    virtual HRESULT STDMETHODCALLTYPE LockVulkanQueue(ID3D12CommandQueue* queue) = 0;
    virtual HRESULT STDMETHODCALLTYPE UnlockVulkanQueue(ID3D12CommandQueue* queue) = 0;
};

MIDL_INTERFACE("22a70184-a6a4-4c24-bf97-7d6df9f12d8a")
ID3D12DXVKInteropDevice3 : public ID3D12DXVKInteropDevice2 {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanHeapInfo(ID3D12Heap* heap, UINT64* memory, UINT64* offset, UINT32* type) = 0;
};

MIDL_INTERFACE("33d8b5a1-a43c-4538-a215-f0fb8590d6b4")
ID3D12DXVKInteropDevice4 : public ID3D12DXVKInteropDevice3 {
    virtual HRESULT STDMETHODCALLTYPE CreateCpuVisibleVidmemHeap(const D3D12_HEAP_DESC* desc, REFIID iid, void** heap) = 0;
};

MIDL_INTERFACE("77a86b09-2bea-4801-b89a-37648e104af1")
ID3D12GraphicsCommandListExt : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetVulkanHandle(
        VkCommandBuffer * pVkCommandBuffer) = 0;

    virtual HRESULT STDMETHODCALLTYPE LaunchCubinShader(
        D3D12_CUBIN_DATA_HANDLE * handle,
        UINT32 block_x,
        UINT32 block_y,
        UINT32 block_z,
        const void* params,
        UINT32 param_size) = 0;
};

MIDL_INTERFACE("d53b0028-afb4-4b65-a4f1-7b0daaa65b4f")
ID3D12GraphicsCommandListExt1 : public ID3D12GraphicsCommandListExt {
    virtual HRESULT STDMETHODCALLTYPE LaunchCubinShaderEx(
        D3D12_CUBIN_DATA_HANDLE * handle,
        UINT32 block_x,
        UINT32 block_y,
        UINT32 block_z,
        UINT32 smem_size,
        const void* params,
        UINT32 param_size,
        const void* raw_params,
        UINT32 raw_params_count) = 0;
};

MIDL_INTERFACE("3bb8ce38-abef-484f-8f88-d5af90ac19fb")
ID3D12GraphicsCommandListExt2 : public ID3D12GraphicsCommandListExt1 {
    virtual BOOL STDMETHODCALLTYPE VerifyOpacityMicromapArrayNVAPI(
        D3D12_GPU_VIRTUAL_ADDRESS opacity_micromap_array) = 0;
};

MIDL_INTERFACE("01d74b77-3b0f-4029-b0d7-39d5728a9520")
ID3D12PartitionedTlasCommandList : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE BuildPartitionedTlas(const VkBuildPartitionedAccelerationStructureInfoNV *info) = 0;
};

MIDL_INTERFACE("27811d5b-eab4-4e57-8288-89d7b65370da")
ID3D12ClusterCommandList : public ID3D12GraphicsCommandListExt2 {
    // GPU records and size outputs follow the D3D12 NVAPI contract.
    virtual HRESULT STDMETHODCALLTYPE BuildNvapiClusters(const VkClusterAccelerationStructureCommandsInfoNV *commands) = 0;
};

MIDL_INTERFACE("40ed3f96-e773-e9bc-fc0c-e95560c99ad6")
ID3D12CommandQueueExt : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE NotifyOutOfBandCommandQueue(
        D3D12_OUT_OF_BAND_CQ_TYPE type) = 0;
};

#ifndef _MSC_VER
__CRT_UUID_DECL(ID3D12DeviceExt, 0x11ea7a1a, 0x0f6a, 0x49bf, 0xb6, 0x12, 0x3e, 0x30, 0xf8, 0xe2, 0x01, 0xdd);
__CRT_UUID_DECL(ID3D12DeviceExt1, 0x099a73fd, 0x2199, 0x4f45, 0xbf, 0x48, 0x0e, 0xb8, 0x6f, 0x6f, 0xdb, 0x65);
__CRT_UUID_DECL(ID3D12DeviceExt2, 0xe859c4ac, 0xba8f, 0x41c4, 0x8e, 0xac, 0x11, 0x37, 0xfd, 0xe6, 0x15, 0x8d);
__CRT_UUID_DECL(ID3D12DeviceExt3, 0x3aefa75c, 0xc9f3, 0x4b7f, 0xa1, 0x80, 0x5d, 0xf6, 0x95, 0xd0, 0x83, 0xbf);
__CRT_UUID_DECL(ID3D12DeviceExt4, 0xa91b5617, 0xa06a, 0x4d6f, 0xb4, 0x37, 0x03, 0xeb, 0xbe, 0xf9, 0x14, 0x15);
__CRT_UUID_DECL(ID3D12NvShaderPipelineDevice, 0x4eb14a2b, 0xbe9c, 0x4516, 0x85, 0x73, 0xb6, 0xe8, 0x45, 0x6e, 0x2b, 0x69);
__CRT_UUID_DECL(ID3D12NvShaderPipelineDevice1, 0xca8add36, 0xe907, 0x44cd, 0xac, 0x4f, 0xb5, 0x6f, 0x4c, 0x72, 0x66, 0x37);
__CRT_UUID_DECL(ID3D12NvShaderDefaultDevice, 0x85194de3, 0x3e52, 0x4832, 0xbb, 0x7e, 0x5e, 0x14, 0xd2, 0x5d, 0xd5, 0x06);
__CRT_UUID_DECL(ID3D12PartitionedTlasDevice, 0x6ee5782a, 0x65db, 0x4f4e, 0xb1, 0xed, 0x52, 0x62, 0x27, 0x3f, 0x7e, 0x42);
__CRT_UUID_DECL(ID3D12ClusterDevice, 0xdd310f2d, 0x650e, 0x4ff9, 0xb8, 0xbd, 0x4a, 0x3e, 0x52, 0x96, 0x2c, 0xc5);
__CRT_UUID_DECL(ID3D12DeviceExt5, 0xe51323f6, 0x3541, 0x4ddf, 0x89, 0x4d, 0x8a, 0x8c, 0x70, 0xe3, 0xe4, 0x27);
__CRT_UUID_DECL(ID3D12DXVKInteropDevice, 0x39da4e09, 0xbd1c, 0x4198, 0x9f, 0xae, 0x86, 0xbb, 0xe3, 0xbe, 0x41, 0xfd);
__CRT_UUID_DECL(ID3D12DXVKInteropDevice1, 0x902d8115, 0x59eb, 0x4406, 0x95, 0x18, 0xfe, 0x00, 0xf9, 0x91, 0xee, 0x65);
__CRT_UUID_DECL(ID3D12DXVKInteropDevice2, 0x90ecf26e, 0xb212, 0x43f5, 0xb6, 0x2a, 0x82, 0x5a, 0xd7, 0xb1, 0x38, 0x5e);
__CRT_UUID_DECL(ID3D12DXVKInteropDevice3, 0x22a70184, 0xa6a4, 0x4c24, 0xbf, 0x97, 0x7d, 0x6d, 0xf9, 0xf1, 0x2d, 0x8a);
__CRT_UUID_DECL(ID3D12DXVKInteropDevice4, 0x33d8b5a1, 0xa43c, 0x4538, 0xa2, 0x15, 0xf0, 0xfb, 0x85, 0x90, 0xd6, 0xb4);
__CRT_UUID_DECL(ID3D12GraphicsCommandListExt, 0x77a86b09, 0x2bea, 0x4801, 0xb8, 0x9a, 0x37, 0x64, 0x8e, 0x10, 0x4a, 0xf1);
__CRT_UUID_DECL(ID3D12GraphicsCommandListExt1, 0xd53b0028, 0xafb4, 0x4b65, 0xa4, 0xf1, 0x7b, 0x0d, 0xaa, 0xa6, 0x5b, 0x4f);
__CRT_UUID_DECL(ID3D12PartitionedTlasCommandList, 0x01d74b77, 0x3b0f, 0x4029, 0xb0, 0xd7, 0x39, 0xd5, 0x72, 0x8a, 0x95, 0x20);
__CRT_UUID_DECL(ID3D12ClusterCommandList, 0x27811d5b, 0xeab4, 0x4e57, 0x82, 0x88, 0x89, 0xd7, 0xb6, 0x53, 0x70, 0xda);
__CRT_UUID_DECL(ID3D12GraphicsCommandListExt2, 0x3bb8ce38, 0xabef, 0x484f, 0x8f, 0x88, 0xd5, 0xaf, 0x90, 0xac, 0x19, 0xfb);
__CRT_UUID_DECL(ID3D12CommandQueueExt, 0x40ed3f96, 0xe773, 0xe9bc, 0xfc, 0x0c, 0xe9, 0x55, 0x60, 0xc9, 0x9a, 0xd6);
#endif
