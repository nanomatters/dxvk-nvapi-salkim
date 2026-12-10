#pragma once

#include "../../src/nvapi_private.h"
#include "../../src/shared/vk.h"

using namespace trompeloeil;

struct ConfigureProps {
    VkPhysicalDeviceProperties* props;
    VkPhysicalDeviceIDProperties* idProps;
    VkPhysicalDevicePCIBusInfoPropertiesEXT* pciBusInfoProps;
    VkPhysicalDeviceDriverPropertiesKHR* driverProps;
    VkPhysicalDeviceFragmentShadingRatePropertiesKHR* fragmentShadingRateProps;
    VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR* computeShaderDerivativesProps;
    VkPhysicalDeviceRayTracingInvocationReorderPropertiesNV* rayTracingInvocationReorderProps;
};

class VkDeviceMock {
    MAKE_MOCK4(vkCreateSemaphore, VkResult(VkDevice, const VkSemaphoreCreateInfo*, const VkAllocationCallbacks*, VkSemaphore*));
    MAKE_MOCK3(vkDestroySemaphore, void(VkDevice, VkSemaphore, const VkAllocationCallbacks*));
    MAKE_MOCK2(vkSignalSemaphore, VkResult(VkDevice, const VkSemaphoreSignalInfo*));
    MAKE_MOCK4(vkSetLatencySleepModeLegacyNV, void(VkDevice, VkBool32, VkBool32, uint32_t));
    MAKE_MOCK3(vkLatencySleepLegacyNV, void(VkDevice, VkSemaphore, uint64_t));
    MAKE_MOCK2(vkGetLatencyTimingsLegacyNV, void(VkDevice, void*));
    MAKE_MOCK3(vkSetLatencyMarkerLegacyNV, void(VkDevice, uint64_t, uint32_t));
    MAKE_MOCK2(vkGetSleepStatusLegacyNV, void(VkDevice, VkBool32*));
    MAKE_MOCK1(vkShutdownLatencyDeviceLegacyNV, void(VkDevice));
    MAKE_MOCK2(vkSetLatencySleepModeDXVK, VkResult(VkDevice, const VkLatencySleepModeInfoNV*));
    MAKE_MOCK3(vkLatencySleepDXVK, VkResult(VkDevice, VkSemaphore, uint64_t));
    MAKE_MOCK2(vkGetLatencyTimingsDXVK, void(VkDevice, VkGetLatencyMarkerInfoNV*));
    MAKE_MOCK2(vkSetLatencyMarkerDXVK, void(VkDevice, const VkSetLatencyMarkerInfoNV*));

    static VkResult VKAPI_CALL CreateSemaphore(VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore) {
        return reinterpret_cast<VkDeviceMock*>(device)->vkCreateSemaphore(device, pCreateInfo, pAllocator, pSemaphore);
    }
    static void VKAPI_CALL DestroySemaphore(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator) {
        reinterpret_cast<VkDeviceMock*>(device)->vkDestroySemaphore(device, semaphore, pAllocator);
    }
    static VkResult VKAPI_CALL SignalSemaphore(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo) {
        return reinterpret_cast<VkDeviceMock*>(device)->vkSignalSemaphore(device, pSignalInfo);
    }
    static void VKAPI_CALL SetLatencySleepModeLegacyNV(VkDevice device, VkBool32 lowLatencyMode, VkBool32 lowLatencyBoost, uint32_t minimumIntervalUs) {
        reinterpret_cast<VkDeviceMock*>(device)->vkSetLatencySleepModeLegacyNV(device, lowLatencyMode, lowLatencyBoost, minimumIntervalUs);
    }
    static void VKAPI_CALL LatencySleepLegacyNV(VkDevice device, VkSemaphore signalSemaphore, uint64_t value) {
        reinterpret_cast<VkDeviceMock*>(device)->vkLatencySleepLegacyNV(device, signalSemaphore, value);
    }
    static void VKAPI_CALL GetLatencyTimingsLegacyNV(VkDevice device, void* pTimings) {
        reinterpret_cast<VkDeviceMock*>(device)->vkGetLatencyTimingsLegacyNV(device, pTimings);
    }
    static void VKAPI_CALL SetLatencyMarkerLegacyNV(VkDevice device, uint64_t frameID, uint32_t marker) {
        reinterpret_cast<VkDeviceMock*>(device)->vkSetLatencyMarkerLegacyNV(device, frameID, marker);
    }
    static void VKAPI_CALL GetSleepStatusLegacyNV(VkDevice device, VkBool32* pLowLatencyMode) {
        reinterpret_cast<VkDeviceMock*>(device)->vkGetSleepStatusLegacyNV(device, pLowLatencyMode);
    }
    static void VKAPI_CALL ShutdownLatencyDeviceLegacyNV(VkDevice device) {
        reinterpret_cast<VkDeviceMock*>(device)->vkShutdownLatencyDeviceLegacyNV(device);
    }
    static VkResult VKAPI_CALL UnsupportedReflex(VkDevice) { return VK_ERROR_EXTENSION_NOT_PRESENT; }
    static VkResult VKAPI_CALL GetReflexSupportDXVK(VkDevice) { return VK_SUCCESS; }

    static VkResult VKAPI_CALL SetLatencySleepModeDXVK(VkDevice device, const VkLatencySleepModeInfoNV* pSleepModeInfo) {
        return reinterpret_cast<VkDeviceMock*>(device)->vkSetLatencySleepModeDXVK(device, pSleepModeInfo);
    }
    static VkResult VKAPI_CALL LatencySleepDXVK(VkDevice device, VkSemaphore semaphore, uint64_t value) {
        return reinterpret_cast<VkDeviceMock*>(device)->vkLatencySleepDXVK(device, semaphore, value);
    }
    static void VKAPI_CALL GetLatencyTimingsDXVK(VkDevice device, VkGetLatencyMarkerInfoNV* pLatencyMarkerInfo) {
        reinterpret_cast<VkDeviceMock*>(device)->vkGetLatencyTimingsDXVK(device, pLatencyMarkerInfo);
    }
    static void VKAPI_CALL SetLatencyMarkerDXVK(VkDevice device, const VkSetLatencyMarkerInfoNV* pLatencyMarkerInfo) {
        reinterpret_cast<VkDeviceMock*>(device)->vkSetLatencyMarkerDXVK(device, pLatencyMarkerInfo);
    }
};

class VkPhysicalDeviceMock {
    MAKE_MOCK3(vkGetPhysicalDeviceQueueFamilyProperties, void(VkPhysicalDevice, uint32_t*, VkQueueFamilyProperties*));

    static void GetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties) {
        reinterpret_cast<VkPhysicalDeviceMock*>(physicalDevice)->vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
    }
};

class VkQueueMock {
    MAKE_MOCK2(vkQueueNotifyOutOfBandLegacyNV, void(VkQueue, uint32_t));
    MAKE_MOCK2(vkQueueNotifyOutOfBandNV, void(VkQueue, const VkOutOfBandQueueTypeInfoNV*));

    static void VKAPI_CALL QueueNotifyOutOfBandLegacyNV(VkQueue queue, uint32_t queueType) {
        reinterpret_cast<VkQueueMock*>(queue)->vkQueueNotifyOutOfBandLegacyNV(queue, queueType);
    }
    static void VKAPI_CALL QueueNotifyOutOfBandNV(VkQueue queue, const VkOutOfBandQueueTypeInfoNV* pQueueTypeInfo) {
        reinterpret_cast<VkQueueMock*>(queue)->vkQueueNotifyOutOfBandNV(queue, pQueueTypeInfo);
    }
};

class VkMock final : public mock_interface<dxvk::Vk> {
    IMPLEMENT_CONST_MOCK0(IsAvailable);
    IMPLEMENT_CONST_MOCK2(GetInstanceProcAddr);
    IMPLEMENT_CONST_MOCK2(GetDeviceProcAddr);
    IMPLEMENT_CONST_MOCK2(GetPhysicalDeviceApiVersion);
    IMPLEMENT_CONST_MOCK2(GetDeviceExtensions);
    IMPLEMENT_CONST_MOCK3(GetPhysicalDeviceProperties2);

    [[nodiscard]] static std::array<std::unique_ptr<expectation>, 2> ConfigureDefaultPFN(VkMock& mock) {
        return {
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkCreateSemaphore"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::CreateSemaphore)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkDestroySemaphore"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::DestroySemaphore))};
    }

    [[nodiscard]] static std::array<std::unique_ptr<expectation>, 2> ConfigureSignalSemaphorePFN(VkMock& mock, bool khr) {
        return {
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSignalSemaphore"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(khr ? nullptr : VkDeviceMock::SignalSemaphore)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSignalSemaphoreKHR"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(khr ? VkDeviceMock::SignalSemaphore : nullptr))};
    }

    [[nodiscard]] static std::array<std::unique_ptr<expectation>, 8> ConfigureLLLegacyPFN(VkMock& mock) {
        return {
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSignalSemaphore"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SignalSemaphore)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencySleepModeLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SetLatencySleepModeLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkLatencySleepLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::LatencySleepLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetLatencyTimingsLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::GetLatencyTimingsLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencyMarkerLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SetLatencyMarkerLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkQueueNotifyOutOfBandLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkQueueMock::QueueNotifyOutOfBandLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetSleepStatusLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::GetSleepStatusLegacyNV)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkShutdownLatencyDeviceLegacyNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::ShutdownLatencyDeviceLegacyNV))};
    }

    [[nodiscard]] static std::array<std::unique_ptr<expectation>, 14> ConfigureLL2PFN(VkMock& mock) {
        return {
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSignalSemaphore"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SignalSemaphore)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencySleepModeLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkLatencySleepLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetLatencyTimingsLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencyMarkerLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkQueueNotifyOutOfBandLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetSleepStatusLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkShutdownLatencyDeviceLegacyNV"))))
                .RETURN(nullptr),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetReflexSupportDXVK"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::GetReflexSupportDXVK)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencySleepModeDXVK"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SetLatencySleepModeDXVK)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkLatencySleepDXVK"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::LatencySleepDXVK)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkGetLatencyTimingsDXVK"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::GetLatencyTimingsDXVK)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkSetLatencyMarkerDXVK"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkDeviceMock::SetLatencyMarkerDXVK)),
            NAMED_ALLOW_CALL(mock, GetDeviceProcAddr(_, eq(std::string_view("vkQueueNotifyOutOfBandNV"))))
                .RETURN(reinterpret_cast<PFN_vkVoidFunction>(VkQueueMock::QueueNotifyOutOfBandNV))};
    }

    static void ConfigureGetPhysicalDeviceProperties2(
        VkPhysicalDeviceProperties2* props,
        std::function<void(ConfigureProps)> configure) { // NOLINT(performance-unnecessary-value-param)
        auto vkProps = ConfigureProps{
            .props = &props->properties,
            .idProps = nullptr,
            .pciBusInfoProps = nullptr,
            .driverProps = nullptr,
            .fragmentShadingRateProps = nullptr,
            .computeShaderDerivativesProps = nullptr,
            .rayTracingInvocationReorderProps = nullptr};

        auto next = reinterpret_cast<VkBaseOutStructure*>(props);
        while (next != nullptr) {
            switch (next->sType) {
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES: {
                    vkProps.idProps = reinterpret_cast<VkPhysicalDeviceIDProperties*>(next);
                    break;
                }
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT: {
                    vkProps.pciBusInfoProps = reinterpret_cast<VkPhysicalDevicePCIBusInfoPropertiesEXT*>(next);
                    break;
                }
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES_KHR: {
                    vkProps.driverProps = reinterpret_cast<VkPhysicalDeviceDriverPropertiesKHR*>(next);
                    break;
                }
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR: {
                    vkProps.fragmentShadingRateProps = reinterpret_cast<VkPhysicalDeviceFragmentShadingRatePropertiesKHR*>(next);
                    break;
                }
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_PROPERTIES_KHR: {
                    vkProps.computeShaderDerivativesProps = reinterpret_cast<VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR*>(next);
                    break;
                }
                case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_INVOCATION_REORDER_PROPERTIES_NV: {
                    vkProps.rayTracingInvocationReorderProps = reinterpret_cast<VkPhysicalDeviceRayTracingInvocationReorderPropertiesNV*>(next);
                    break;
                }
                default:
                    break;
            }

            next = next->pNext;
        }

        configure(vkProps);
    }
};
