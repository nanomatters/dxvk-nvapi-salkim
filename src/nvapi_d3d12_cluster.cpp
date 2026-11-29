// SPDX-License-Identifier: MIT
#include "nvapi_globals.h"
#include "interfaces/vkd3d-proton_interfaces.h"
#include "util/com_pointer.h"
#include "util/util_env.h"
#include "util/util_statuscode.h"
#include <limits>

using namespace dxvk;

namespace {
    VkFormat clusterVertexFormat(NvU32 format) {
        switch (format) {
            case DXGI_FORMAT_R32G32B32_FLOAT: return VK_FORMAT_R32G32B32_SFLOAT;
            case DXGI_FORMAT_R32G32_FLOAT: return VK_FORMAT_R32G32_SFLOAT;
            case DXGI_FORMAT_R16G16B16A16_FLOAT: return VK_FORMAT_R16G16B16A16_SFLOAT;
            case DXGI_FORMAT_R16G16_FLOAT: return VK_FORMAT_R16G16_SFLOAT;
            case DXGI_FORMAT_R16G16B16A16_SNORM: return VK_FORMAT_R16G16B16A16_SNORM;
            case DXGI_FORMAT_R16G16_SNORM: return VK_FORMAT_R16G16_SNORM;
            case DXGI_FORMAT_R16G16B16A16_UNORM: return VK_FORMAT_R16G16B16A16_UNORM;
            case DXGI_FORMAT_R16G16_UNORM: return VK_FORMAT_R16G16_UNORM;
            case DXGI_FORMAT_R10G10B10A2_UNORM: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
            case DXGI_FORMAT_R8G8B8A8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_R8G8_UNORM: return VK_FORMAT_R8G8_UNORM;
            case DXGI_FORMAT_R8G8B8A8_SNORM: return VK_FORMAT_R8G8B8A8_SNORM;
            case DXGI_FORMAT_R8G8_SNORM: return VK_FORMAT_R8G8_SNORM;
            default: return VK_FORMAT_UNDEFINED;
        }
    }

    using Move = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_MOVE_ARGS;
    using Blas = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_CLUSTER_ARGS;
    using Triangles = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_CLUSTER_ARGS;
    using Template = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_TRIANGLE_TEMPLATE_ARGS;
    using Instance = NVAPI_D3D12_RAYTRACING_ACCELERATION_STRUCTURE_MULTI_INDIRECT_INSTANTIATE_TEMPLATE_ARGS;

    static_assert(sizeof(Move) == sizeof(VkClusterAccelerationStructureMoveObjectsInfoNV));
    static_assert(sizeof(Blas) == sizeof(VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV));
    static_assert(offsetof(Blas, clusterVAs) == offsetof(VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV, clusterReferences));
    static_assert(sizeof(Triangles) == sizeof(VkClusterAccelerationStructureBuildTriangleClusterInfoNV));
    static_assert(offsetof(Triangles, indexBuffer) == offsetof(VkClusterAccelerationStructureBuildTriangleClusterInfoNV, indexBuffer));
    static_assert(sizeof(Template) == sizeof(VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV));
    static_assert(offsetof(Template, instantiationBoundingBoxLimit) == offsetof(VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV, instantiationBoundingBoxLimit));
    static_assert(sizeof(Instance) == sizeof(VkClusterAccelerationStructureInstantiateClusterInfoNV));
    static_assert(offsetof(Instance, vertexBuffer) == offsetof(VkClusterAccelerationStructureInstantiateClusterInfoNV, vertexBuffer));

    struct ClusterInputs {
        VkClusterAccelerationStructureInputInfoNV info{};
        VkClusterAccelerationStructureClustersBottomLevelInputNV blas{};
        VkClusterAccelerationStructureTriangleClusterInputNV triangles{};
        VkClusterAccelerationStructureMoveObjectsInputNV move{};
        unsigned recordSize = 0;

        bool decode(const NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_INPUTS& in) {
            using Flags = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAGS;
            constexpr Flags fastTrace = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_TRACE;
            constexpr Flags fastBuild = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_FAST_BUILD;
            constexpr Flags noOverlap = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_NO_OVERLAP;
            constexpr Flags allowOmm = NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_FLAG_ALLOW_OMM;
            if ((in.flags & ~(fastTrace | fastBuild | noOverlap | allowOmm)) ||
                ((in.flags & fastTrace) && (in.flags & fastBuild)) ||
                static_cast<unsigned>(in.mode) > NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MODE_GET_SIZES)
                return false;

            info.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV;
            info.maxAccelerationStructureCount = in.maxArgCount;
            info.opMode = static_cast<VkClusterAccelerationStructureOpModeNV>(in.mode);
            info.opType = static_cast<VkClusterAccelerationStructureOpTypeNV>(in.type);
            if (in.flags & fastTrace) info.flags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
            if (in.flags & fastBuild) info.flags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
            if (in.flags & allowOmm) info.flags |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_CLUSTER_OPACITY_MICROMAPS_BIT_NV;
            switch (in.type) {
                case NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_MOVE_CLUSTER_OBJECT:
                    if (static_cast<unsigned>(in.movesDesc.type) > NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_MOVE_TYPE_TEMPLATE)
                        return false;
                    move.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_MOVE_OBJECTS_INPUT_NV;
                    move.type = static_cast<VkClusterAccelerationStructureTypeNV>(in.movesDesc.type);
                    move.noMoveOverlap = !!(in.flags & noOverlap);
                    move.maxMovedBytes = in.movesDesc.maxBytesMoved;
                    info.opInput.pMoveObjects = &move;
                    recordSize = sizeof(Move);
                    return true;
                case NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_BLAS_FROM_CLAS:
                    blas.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_CLUSTERS_BOTTOM_LEVEL_INPUT_NV;
                    blas.maxTotalClusterCount = in.clasDesc.maxTotalClasCount;
                    blas.maxClusterCountPerAccelerationStructure = in.clasDesc.maxClasCountPerArg;
                    info.opInput.pClustersBottomLevel = &blas;
                    recordSize = sizeof(Blas);
                    return true;
                case NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLAS_FROM_TRIANGLES:
                    recordSize = sizeof(Triangles);
                    break;
                case NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_BUILD_CLUSTER_TEMPLATES_FROM_TRIANGLES:
                    recordSize = sizeof(Template);
                    break;
                case NVAPI_D3D12_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_TYPE_INSTANTIATE_CLUSTER_TEMPLATES:
                    recordSize = sizeof(Instance);
                    break;
                default:
                    return false;
            }
            const auto& t = in.trianglesDesc;
            triangles.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_TRIANGLE_CLUSTER_INPUT_NV;
            triangles.vertexFormat = clusterVertexFormat(t.vertexFormat);
            triangles.maxGeometryIndexValue = t.maxGeometryIndexValue;
            triangles.maxClusterUniqueGeometryCount = std::max<NvU32>(1, t.maxUniqueGeometryCountPerArg);
            triangles.maxClusterTriangleCount = t.maxTriangleCountPerArg;
            triangles.maxClusterVertexCount = t.maxVertexCountPerArg;
            triangles.maxTotalTriangleCount = t.maxTotalTriangleCount;
            triangles.maxTotalVertexCount = t.maxTotalVertexCount;
            triangles.minPositionTruncateBitCount = t.minPositionTruncateBitCount;
            info.opInput.pTriangleClusters = &triangles;
            return triangles.vertexFormat != VK_FORMAT_UNDEFINED && t.maxGeometryIndexValue <= NVAPI_D3D12_RAYTRACING_MAXIMUM_GEOMETRY_INDEX &&
                t.maxUniqueGeometryCountPerArg <= 256 && t.maxTriangleCountPerArg <= 256 && t.maxVertexCountPerArg <= 256 &&
                t.minPositionTruncateBitCount <= 32;
        }
    };

    bool region(VkStridedDeviceAddressRegionKHR& out, const D3D12_GPU_VIRTUAL_ADDRESS_AND_STRIDE& array,
                unsigned width, unsigned alignment, unsigned count) {
        out.deviceAddress = array.StartAddress;
        out.stride = array.StartAddress && array.StrideInBytes ? array.StrideInBytes : width;
        if (out.stride < width || out.stride % alignment || array.StartAddress % alignment ||
            (count && out.stride > std::numeric_limits<uint64_t>::max() / count))
            return false;
        out.size = array.StartAddress ? out.stride * count : 0;
        return true;
    }

    // GPU operation records are read directly by Vulkan. Both APIs use the
    // same operation values, instance flags and address/stride pairs.
    using PtlasOp = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP;
    using PtlasWrite = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_INSTANCE;
    using PtlasUpdate = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_UPDATE_INSTANCE;
    using PtlasPartition = NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_ARG_WRITE_PARTITION;

    static_assert(sizeof(PtlasOp) == sizeof(VkBuildPartitionedAccelerationStructureIndirectCommandNV));
    static_assert(offsetof(PtlasOp, type) == offsetof(VkBuildPartitionedAccelerationStructureIndirectCommandNV, opType));
    static_assert(offsetof(PtlasOp, count) == offsetof(VkBuildPartitionedAccelerationStructureIndirectCommandNV, argCount));
    static_assert(offsetof(PtlasOp, data) == offsetof(VkBuildPartitionedAccelerationStructureIndirectCommandNV, argData));
    static_assert(sizeof(PtlasOp::data) == sizeof(VkStridedDeviceAddressNV));
    static_assert(offsetof(D3D12_GPU_VIRTUAL_ADDRESS_AND_STRIDE, StrideInBytes) == offsetof(VkStridedDeviceAddressNV, strideInBytes));
    static_assert(sizeof(PtlasWrite) == sizeof(VkPartitionedAccelerationStructureWriteInstanceDataNV));
    static_assert(offsetof(PtlasWrite, userAABB) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, explicitAABB));
    static_assert(offsetof(PtlasWrite, instanceID) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, instanceID));
    static_assert(offsetof(PtlasWrite, instanceMask) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, instanceMask));
    static_assert(offsetof(PtlasWrite, instanceContributionToHitGroupIndex) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, instanceContributionToHitGroupIndex));
    static_assert(offsetof(PtlasWrite, instanceFlags) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, instanceFlags));
    static_assert(offsetof(PtlasWrite, instanceIndex) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, instanceIndex));
    static_assert(offsetof(PtlasWrite, partitionIndex) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, partitionIndex));
    static_assert(offsetof(PtlasWrite, accelerationStructure) == offsetof(VkPartitionedAccelerationStructureWriteInstanceDataNV, accelerationStructure));
    static_assert(sizeof(PtlasUpdate) == sizeof(VkPartitionedAccelerationStructureUpdateInstanceDataNV));
    static_assert(offsetof(PtlasUpdate, instanceContributionToHitGroupIndex) == offsetof(VkPartitionedAccelerationStructureUpdateInstanceDataNV, instanceContributionToHitGroupIndex));
    static_assert(offsetof(PtlasUpdate, accelerationStructure) == offsetof(VkPartitionedAccelerationStructureUpdateInstanceDataNV, accelerationStructure));
    static_assert(sizeof(PtlasPartition) == sizeof(VkPartitionedAccelerationStructureWritePartitionTranslationDataNV));
    static_assert(offsetof(PtlasPartition, partitionTranslation) == offsetof(VkPartitionedAccelerationStructureWritePartitionTranslationDataNV, partitionTranslation));
    static_assert(unsigned(NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_INSTANCE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_WRITE_INSTANCE_NV);
    static_assert(unsigned(NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_UPDATE_INSTANCE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_UPDATE_INSTANCE_NV);
    static_assert(unsigned(NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_OP_WRITE_PARTITION) == VK_PARTITIONED_ACCELERATION_STRUCTURE_OP_TYPE_WRITE_PARTITION_TRANSLATION_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_PARTITION_INDEX_GLOBAL_PARTITION) == VK_PARTITIONED_ACCELERATION_STRUCTURE_PARTITION_INDEX_GLOBAL_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCE_FLAG_TRIANGLE_FACING_CULL_DISABLE_BIT_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_INSTANCE_FLAG_TRIANGLE_FRONT_COUNTERCLOCKWISE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCE_FLAG_TRIANGLE_FLIP_FACING_BIT_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_INSTANCE_FLAG_FORCE_OPAQUE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCE_FLAG_FORCE_OPAQUE_BIT_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_INSTANCE_FLAG_FORCE_NON_OPAQUE) == VK_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCE_FLAG_FORCE_NO_OPAQUE_BIT_NV);
    static_assert(unsigned(NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_INSTANCE_FLAG_ENABLE_EXPLICIT_AABB) == VK_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCE_FLAG_ENABLE_EXPLICIT_BOUNDING_BOX_NV);

    bool partitionedTlasInput(const NVAPI_D3D12_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_INPUTS& in,
                             VkPartitionedAccelerationStructureInstancesInputNV& out, VkPartitionedAccelerationStructureFlagsNV& flags) {
        constexpr auto fastTrace = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_FLAG_FAST_TRACE;
        constexpr auto fastBuild = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_FLAG_FAST_BUILD;
        constexpr auto translate = NVAPI_D3D12_RAYTRACING_PARTITIONED_TLAS_FLAG_ENABLE_PARTITION_TRANSLATION;
        constexpr unsigned limit = 1u << 24;
        if ((in.flags & ~(fastTrace | fastBuild | translate)) || ((in.flags & fastTrace) && (in.flags & fastBuild)) ||
            in.instanceCount > limit || in.maxInstancePerPartitionCount > limit ||
            in.partitionCount > limit || in.maxInstanceInGlobalPartitionCount > limit)
            return false;

        out.sType = VK_STRUCTURE_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_INSTANCES_INPUT_NV;
        if (in.flags & fastTrace) out.flags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        if (in.flags & fastBuild) out.flags |= VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;
        if (in.flags & translate) {
            flags.sType = VK_STRUCTURE_TYPE_PARTITIONED_ACCELERATION_STRUCTURE_FLAGS_NV;
            flags.enablePartitionTranslation = VK_TRUE;
            out.pNext = &flags;
        }
        out.instanceCount = in.instanceCount;
        out.maxInstancePerPartitionCount = in.maxInstancePerPartitionCount;
        out.partitionCount = in.partitionCount;
        out.maxInstanceInGlobalPartitionCount = in.maxInstanceInGlobalPartitionCount;
        return true;
    }

    NvAPI_Status buildStatus(std::string_view name, HRESULT hr, bool& logged) {
        if (hr == E_INVALIDARG) return InvalidArgument(name);
        if (hr == E_NOTIMPL) return NotSupported(name);
        if (hr == E_OUTOFMEMORY) return NVAPI_OUT_OF_MEMORY;
        return FAILED(hr) ? Error(name) : Ok(name, logged);
    }
}

NVAPI_FUNCTION NvAPI_D3D12_GetRaytracingMultiIndirectClusterOperationRequirementsInfo(
    ID3D12Device5* device, const NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS* params) {
    static constexpr auto n = FUNC;
    thread_local bool logged = false;
    if (!nvapiAdapterRegistry) return ApiNotInitialized(n);
    if (!device || !params) return InvalidPointer(n);
    if (params->version != NVAPI_GET_RAYTRACING_MULTI_INDIRECT_CLUSTER_OPERATION_REQUIREMENTS_INFO_PARAMS_VER1)
        return IncompatibleStructVersion(n, params->version);
    if (!params->pInput || !params->pInfo) return InvalidPointer(n);
    Com<ID3D12ClusterDevice> clusters;
    if (!env::isD3d12NvShaderExtnEnabled() || FAILED(device->QueryInterface(IID_PPV_ARGS(&clusters))))
        return NotSupported(n);
    ClusterInputs input;
    if (!input.decode(*params->pInput)) return InvalidArgument(n);
    return buildStatus(n, clusters->GetNvapiClusterRequirements(&input.info,
        &params->pInfo->resultDataMaxSizeInBytes, &params->pInfo->scratchDataSizeInBytes), logged);
}

NVAPI_FUNCTION NvAPI_D3D12_RaytracingExecuteMultiIndirectClusterOperation(
    ID3D12GraphicsCommandList4* list, const NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS* params) {
    static constexpr auto n = FUNC;
    thread_local bool logged = false;
    if (!nvapiAdapterRegistry) return ApiNotInitialized(n);
    if (!list || !params) return InvalidPointer(n);
    if (params->version != NVAPI_RAYTRACING_EXECUTE_MULTI_INDIRECT_CLUSTER_OPERATION_PARAMS_VER1)
        return IncompatibleStructVersion(n, params->version);
    if (!params->pDesc) return InvalidPointer(n);
    Com<ID3D12ClusterCommandList> clusters;
    if (!env::isD3d12NvShaderExtnEnabled() || FAILED(list->QueryInterface(IID_PPV_ARGS(&clusters))))
        return NotSupported(n);

    const auto& d = *params->pDesc;
    ClusterInputs input;
    if (!input.decode(d.inputs) || (d.addressResolutionFlags & ~0x3fu)) return InvalidArgument(n);
    VkClusterAccelerationStructureCommandsInfoNV cmd{};
    cmd.sType = VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV;
    cmd.input = input.info;
    cmd.addressResolutionFlags = d.addressResolutionFlags;
    if (cmd.input.opMode == VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV)
        cmd.dstImplicitData = d.batchResultData;
    else
        cmd.addressResolutionFlags &= ~VK_CLUSTER_ACCELERATION_STRUCTURE_ADDRESS_RESOLUTION_INDIRECTED_DST_IMPLICIT_DATA_BIT_NV;
    cmd.scratchData = d.batchScratchData;
    cmd.srcInfosCount = d.indirectArgCount;
    if (!cmd.srcInfosCount)
        cmd.addressResolutionFlags &= ~VK_CLUSTER_ACCELERATION_STRUCTURE_ADDRESS_RESOLUTION_INDIRECTED_SRC_INFOS_COUNT_BIT_NV;
    if (!d.destinationAddressArray.StartAddress)
        cmd.addressResolutionFlags &= ~VK_CLUSTER_ACCELERATION_STRUCTURE_ADDRESS_RESOLUTION_INDIRECTED_DST_ADDRESS_ARRAY_BIT_NV;
    if (!d.resultSizeArray.StartAddress)
        cmd.addressResolutionFlags &= ~VK_CLUSTER_ACCELERATION_STRUCTURE_ADDRESS_RESOLUTION_INDIRECTED_DST_SIZES_ARRAY_BIT_NV;
    const unsigned count = d.inputs.maxArgCount;
    if (count && (!d.batchScratchData || !d.indirectArgArray.StartAddress ||
        (cmd.input.opMode == VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV && !cmd.dstImplicitData) ||
        (cmd.input.opMode == VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_EXPLICIT_DESTINATIONS_NV && !d.destinationAddressArray.StartAddress) ||
        (cmd.input.opMode == VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_COMPUTE_SIZES_NV && !d.resultSizeArray.StartAddress)))
        return InvalidArgument(n);
    if (!region(cmd.srcInfosArray, d.indirectArgArray, input.recordSize, 8, count) ||
        !region(cmd.dstAddressesArray, d.destinationAddressArray, 8, 8, count) ||
        !region(cmd.dstSizesArray, d.resultSizeArray, 4, 4, count))
        return InvalidArgument(n);
    return buildStatus(n, clusters->BuildNvapiClusters(&cmd), logged);
}

NVAPI_FUNCTION NvAPI_D3D12_GetRaytracingPartitionedTlasIndirectPrebuildInfo(
    ID3D12Device5* device, const NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS* params) {
    static constexpr auto n = FUNC;
    thread_local bool logged = false;
    if (!nvapiAdapterRegistry) return ApiNotInitialized(n);
    if (!device || !params) return InvalidPointer(n);
    if (params->version != NVAPI_GET_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PREBUILD_INFO_PARAMS_VER1)
        return IncompatibleStructVersion(n, params->version);
    if (!params->pInput || !params->pInfo) return InvalidPointer(n);
    Com<ID3D12PartitionedTlasDevice> ptlas;
    if (!env::isD3d12NvShaderExtnEnabled() || FAILED(device->QueryInterface(IID_PPV_ARGS(&ptlas))))
        return NotSupported(n);

    VkPartitionedAccelerationStructureInstancesInputNV input{};
    VkPartitionedAccelerationStructureFlagsNV flags{};
    if (!partitionedTlasInput(*params->pInput, input, flags))
        return InvalidArgument(n);
    return buildStatus(n, ptlas->GetPartitionedTlasSizes(&input, &params->pInfo->resultDataMaxSizeInBytes,
        &params->pInfo->scratchDataSizeInBytes), logged);
}

NVAPI_FUNCTION NvAPI_D3D12_BuildRaytracingPartitionedTlasIndirect(
    ID3D12GraphicsCommandList4* list, const NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS* params) {
    static constexpr auto n = FUNC;
    thread_local bool logged = false;
    if (!nvapiAdapterRegistry) return ApiNotInitialized(n);
    if (!list || !params) return InvalidPointer(n);
    if (params->version != NVAPI_BUILD_RAYTRACING_PARTITIONED_TLAS_INDIRECT_PARAMS_VER1)
        return IncompatibleStructVersion(n, params->version);
    if (!params->pDesc) return InvalidPointer(n);
    Com<ID3D12PartitionedTlasCommandList> ptlas;
    if (!env::isD3d12NvShaderExtnEnabled() || FAILED(list->QueryInterface(IID_PPV_ARGS(&ptlas))))
        return NotSupported(n);

    const auto& desc = *params->pDesc;
    VkBuildPartitionedAccelerationStructureInfoNV cmd{};
    VkPartitionedAccelerationStructureFlagsNV flags{};
    if (!partitionedTlasInput(desc.inputs, cmd.input, flags) ||
        !desc.destAccelerationStructureData || !desc.scratchAccelerationStructureData || !desc.indirectOps || !desc.indirectOpCount ||
        ((desc.destAccelerationStructureData | desc.srcAccelerationStructureData | desc.scratchAccelerationStructureData) %
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BYTE_ALIGNMENT) ||
        desc.indirectOps % alignof(PtlasOp) || desc.indirectOpCount % sizeof(NvU32))
        return InvalidArgument(n);
    cmd.sType = VK_STRUCTURE_TYPE_BUILD_PARTITIONED_ACCELERATION_STRUCTURE_INFO_NV;
    cmd.srcAccelerationStructureData = desc.srcAccelerationStructureData;
    cmd.dstAccelerationStructureData = desc.destAccelerationStructureData;
    cmd.scratchData = desc.scratchAccelerationStructureData;
    cmd.srcInfos = desc.indirectOps;
    cmd.srcInfosCount = desc.indirectOpCount;
    return buildStatus(n, ptlas->BuildPartitionedTlas(&cmd), logged);
}
