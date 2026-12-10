#include <algorithm>
#include <bit>
#include <cinttypes>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <new>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#define VK_NO_PROTOTYPES

#include <vulkan/vulkan_core.h>

// hijack VKAPI_ATTR before vk_layer.h is included to make sure that vkNegotiateLoaderLayerInterfaceVersion
// has appropriate visibility attribute in its initial declaration / prototype, otherwise MSVC will complain

#undef VKAPI_ATTR

#if defined(_WIN32)
#define VKAPI_ATTR __declspec(dllexport)
#elif defined(__GNUC__)
#define VKAPI_ATTR [[gnu::visibility("default")]]
#else
#error No known visibility attribute
#endif

#include <vulkan/vk_layer.h>

#undef VKAPI_ATTR
// hopefully nobody is going to build this for 32-bit ARM Android
#define VKAPI_ATTR

#include <vkroots.h>

#include "reflex_device.h"

#define LOG_CHANNEL "vkreflex_layer"
#include "log.h"
#include "config.h"
#include "version.h"

using namespace std::literals;

static std::optional<bool> GetFlag(const char* name) {
    auto value = std::getenv(name);

    if (!value)
        return std::nullopt;

    switch (*value) {
        case '0':
            return false;
        case '1':
            return true;
        default:
            return std::nullopt;
    }
}

static bool injectSubmitFrameIDs = false;
static bool injectPresentFrameIDs = false;
static bool injectFrameIDs = injectSubmitFrameIDs || injectPresentFrameIDs;
static bool allowFallbackToOutOfBandFrameID = true;
static bool allowFallbackToPresentFrameID = true;
static bool allowFallbackToSimulationFrameID = true;

static void Init() {
    ::InitLogger("DXVK_NVAPI_VKREFLEX_LAYER_LOG_LEVEL");

    INFO("dxvk-nvapi-vkreflex-layer %s (%s %s, %s, %s)",
        DXVK_NVAPI_VERSION,
        DXVK_NVAPI_BUILD_COMPILER,
        DXVK_NVAPI_BUILD_COMPILER_VERSION,
        DXVK_NVAPI_BUILD_TARGET,
        DXVK_NVAPI_BUILD_TYPE);

#define READ_FLAG(var, env) var = ::GetFlag("DXVK_NVAPI_VKREFLEX_" env).value_or(var)
    READ_FLAG(injectSubmitFrameIDs, "INJECT_SUBMIT_FRAME_IDS");
    READ_FLAG(injectPresentFrameIDs, "INJECT_PRESENT_FRAME_IDS");
    injectFrameIDs = injectSubmitFrameIDs || injectPresentFrameIDs;
    READ_FLAG(allowFallbackToOutOfBandFrameID, "ALLOW_FALLBACK_TO_OOB_FRAME_ID");
    READ_FLAG(allowFallbackToPresentFrameID, "ALLOW_FALLBACK_TO_PRESENT_FRAME_ID");
    READ_FLAG(allowFallbackToSimulationFrameID, "ALLOW_FALLBACK_TO_SIMULATION_FRAME_ID");
#undef READ_FLAG

#define LOG_FLAG(var) INFO("%s = %s", #var, var ? "1" : "0")
    LOG_FLAG(injectSubmitFrameIDs);
    LOG_FLAG(injectPresentFrameIDs);
    LOG_FLAG(allowFallbackToOutOfBandFrameID);
    LOG_FLAG(allowFallbackToPresentFrameID);
    LOG_FLAG(allowFallbackToSimulationFrameID);
#undef LOG_FLAG
}

struct ReflexInstanceContextData {
    const std::string applicationName;
    const std::string engineName;
    uint32_t apiVersion;
};

struct ReflexMarker {
    uint64_t id;
    bool ongoing;
};

struct ReflexDeviceContextData {
    std::mutex mutex;
    std::vector<VkSwapchainKHR> swapchains;
    VkSwapchainKHR configuredSwapchain{};
    VkLatencySleepModeInfoNV latencySleepModeInfo{};
    bool coreTimeline{};

    VkSwapchainKHR activeSwapchain() const {
        return swapchains.size() == 1 ? swapchains.front() : VK_NULL_HANDLE;
    }

    VkResult applySleepMode(const vkroots::VkDeviceDispatch& dispatch, VkDevice device) {
        const auto swapchain = activeSwapchain();
        if (!swapchain || configuredSwapchain == swapchain || !latencySleepModeInfo.sType)
            return VK_SUCCESS;
        auto result = dispatch.SetLatencySleepModeNV(device, swapchain, &latencySleepModeInfo);
        if (result == VK_SUCCESS)
            configuredSwapchain = swapchain;
        return result;
    }

    struct
    {
        ReflexMarker simulation;
        ReflexMarker renderSubmit;
        ReflexMarker present;
        ReflexMarker outOfBandRenderSubmit;
        ReflexMarker outOfBandPresent;
    } markers;
};

struct ReflexQueueContextData {
    bool outOfBandRenderSubmit;
    bool outOfBandPresent;
};

static uint64_t GetFrameId(const ReflexDeviceContextData& deviceContext, bool present, bool outOfBand) {
#define TRY_MARKER(marker)       \
    do {                         \
        if ((marker)->ongoing)   \
            return (marker)->id; \
    } while (0)
    if (!present) {
        if (!outOfBand)
            TRY_MARKER(&deviceContext.markers.renderSubmit);

        if (outOfBand || allowFallbackToOutOfBandFrameID)
            TRY_MARKER(&deviceContext.markers.outOfBandRenderSubmit);

        if (allowFallbackToSimulationFrameID)
            TRY_MARKER(&deviceContext.markers.simulation);
    }
    if (present || allowFallbackToPresentFrameID) {
        if (!outOfBand)
            TRY_MARKER(&deviceContext.markers.present);

        if (outOfBand || allowFallbackToOutOfBandFrameID)
            TRY_MARKER(&deviceContext.markers.outOfBandPresent);
    }
#undef TRY_MARKER

    return 0;
}

// Copy marker state under the same lock used by the device-scoped commands.
// Queue submission and presentation may block, so call the driver after unlocking.
static uint64_t GetQueueFrameId(const vkroots::VkQueueDispatch& dispatch, bool present, VkSwapchainKHR* swapchain = nullptr) {
    auto& context = dispatch.pDeviceDispatch->UserData.cast<ReflexDeviceContextData>();
    std::scoped_lock lock(context.mutex);
    auto active = context.activeSwapchain();
    if (swapchain)
        *swapchain = active;
    if (!active || !context.latencySleepModeInfo.lowLatencyMode)
        return 0;
    bool outOfBand = false;
    if (dispatch.UserData) {
        auto& queue = dispatch.UserData.cast<ReflexQueueContextData>();
        outOfBand = present ? queue.outOfBandPresent : queue.outOfBandRenderSubmit;
    }
    return GetFrameId(context, present, outOfBand);
}

using PFN_VkDeviceDispatchWaitSemaphores = decltype(&vkroots::VkDeviceDispatch::WaitSemaphores);

static VkResult WaitSemaphores(
    PFN_VkDeviceDispatchWaitSemaphores waitSemaphores,
    const vkroots::VkDeviceDispatch& dispatch,
    VkDevice device,
    const VkSemaphoreWaitInfo* pWaitInfo,
    uint64_t timeout) {
    if (logLevel < LogLevel_Debug)
        return std::invoke(waitSemaphores, dispatch, device, pWaitInfo, timeout);

    if (pWaitInfo) {
        switch (pWaitInfo->semaphoreCount) {
            case 0:
                TRACE("(%p, %p { %" PRIu32 ", %" PRIu32 ", [], [] }, %" PRIu64 ")",
                    device, pWaitInfo, pWaitInfo->flags, pWaitInfo->semaphoreCount, timeout);
                break;
            case 1:
                TRACE("(%p, %p { %" PRIu32 ", %" PRIu32 ", [0x%" PRIx64 "], [%" PRIu64 "] }, %" PRIu64 ")",
                    device, pWaitInfo, pWaitInfo->flags, pWaitInfo->semaphoreCount, std::bit_cast<uint64_t>(pWaitInfo->pSemaphores[0]), pWaitInfo->pValues[0], timeout);
                break;
            default:
                TRACE("(%p, %p { %" PRIu32 ", %" PRIu32 ", [0x%" PRIx64 ", ...], [%" PRIu64 ", ...] }, %" PRIu64 ")",
                    device, pWaitInfo, pWaitInfo->flags, pWaitInfo->semaphoreCount, std::bit_cast<uint64_t>(pWaitInfo->pSemaphores[0]), pWaitInfo->pValues[0], timeout);
                break;
        }
    } else {
        TRACE("(%p, %p, %" PRIu64 ")", device, pWaitInfo, timeout);
    }

    auto begin = ::GetTimestamp();

    auto result = std::invoke(waitSemaphores, dispatch, device, pWaitInfo, timeout);

    auto end = ::GetTimestamp();

    auto diff = (end.seconds - begin.seconds) * 1000 + (end.milliseconds - begin.milliseconds);

    DBG("waited for %" PRIi32 " ms", diff);

    return result;
}

using PFN_VkQueueDispatchQueueSubmit2 = decltype(&vkroots::VkQueueDispatch::QueueSubmit2);

static VkResult QueueSubmit2(
    PFN_VkQueueDispatchQueueSubmit2 queueSubmit2,
    const vkroots::VkQueueDispatch& dispatch,
    VkQueue queue,
    uint32_t submitCount,
    const VkSubmitInfo2* pSubmits,
    VkFence fence) {
    if (!injectSubmitFrameIDs)
        return std::invoke(queueSubmit2, dispatch, queue, submitCount, pSubmits, fence);

    if (!dispatch.pDeviceDispatch->UserData)
        return std::invoke(queueSubmit2, dispatch, queue, submitCount, pSubmits, fence);

    if (pSubmits && submitCount) {
        uint64_t id = ::GetQueueFrameId(dispatch, false);

        TRACE("(%p, %" PRIu32 ", %p, %p) frameID = %" PRIu64,
            queue, submitCount, pSubmits, fence, id);

        if (id) {
            auto submitInfos = std::vector<VkSubmitInfo2>{
                pSubmits,
                pSubmits + submitCount,
            };

            auto latencySubmissionPresentIds = std::vector<VkLatencySubmissionPresentIdNV>{submitCount};

            for (auto i = 0u; i < submitCount; ++i) {
                if (vkroots::FindInChain<VkLatencySubmissionPresentIdNV>(submitInfos[i].pNext))
                    continue;
                auto info = &latencySubmissionPresentIds[i];

                info->sType = VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV;
                info->pNext = std::exchange(submitInfos[i].pNext, info);
                info->presentID = id;
            }

            return std::invoke(queueSubmit2, dispatch, queue, submitCount, submitInfos.data(), fence);
        }
    }

    return std::invoke(queueSubmit2, dispatch, queue, submitCount, pSubmits, fence);
}

static constexpr auto gpdp2 = std::string_view{VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME};
static constexpr auto ll = std::string_view{VK_NV_LOW_LATENCY_EXTENSION_NAME};
static constexpr auto ll2 = std::string_view{VK_NV_LOW_LATENCY_2_EXTENSION_NAME};
static constexpr auto ts = std::string_view{VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME};
static constexpr auto pid = std::string_view{VK_KHR_PRESENT_ID_EXTENSION_NAME};

// Similar to vkroots::AddToChain but with const_cast
template <typename Type, typename AnyStruct>
static inline void AddToChain(AnyStruct* pParent, Type* pType) {
    pType->pNext = const_cast<void*>(std::exchange(pParent->pNext, pType));
}

struct VkInstanceOverrides {
    static VkResult CreateInstance(
        PFN_vkCreateInstance pfnCreateInstanceProc,
        const VkInstanceCreateInfo* pCreateInfo,
        const VkAllocationCallbacks* pAllocator,
        VkInstance* pInstance) {
        static std::once_flag initialized{};
        std::call_once(initialized, ::Init);

        if (!pCreateInfo)
            return pfnCreateInstanceProc(pCreateInfo, pAllocator, pInstance);

        auto info = *pCreateInfo;
        auto applicationName = info.pApplicationInfo && info.pApplicationInfo->pApplicationName ? std::string(info.pApplicationInfo->pApplicationName) : std::string("Unknown");
        auto engineName = info.pApplicationInfo && info.pApplicationInfo->pEngineName ? std::string(info.pApplicationInfo->pEngineName) : std::string("Unknown");
        auto apiVersion = info.pApplicationInfo ? info.pApplicationInfo->apiVersion : VK_API_VERSION_1_0;
        std::vector<const char*> extensions;

        if (apiVersion < VK_API_VERSION_1_1) {
            auto end = info.ppEnabledExtensionNames + info.enabledExtensionCount;

            if (!info.ppEnabledExtensionNames || !info.enabledExtensionCount || std::find(info.ppEnabledExtensionNames, end, gpdp2) == end) {
                extensions.reserve(info.enabledExtensionCount + 1);

                if (info.ppEnabledExtensionNames && info.enabledExtensionCount)
                    extensions.assign(info.ppEnabledExtensionNames, end);

                extensions.push_back(gpdp2.data());

                info.ppEnabledExtensionNames = extensions.data();
                info.enabledExtensionCount = extensions.size();
            }
        }

        auto vr = pfnCreateInstanceProc(&info, pAllocator, pInstance);

        if (vr == VK_SUCCESS)
            vkroots::LookupDispatch(*pInstance)->UserData.emplace<ReflexInstanceContextData>(applicationName, engineName, apiVersion);

        return vr;
    }

    static VkResult CreateDevice(
        const vkroots::VkPhysicalDeviceDispatch& dispatch,
        VkPhysicalDevice physicalDevice,
        const VkDeviceCreateInfo* pCreateInfo,
        const VkAllocationCallbacks* pAllocator,
        VkDevice* pDevice) {
        if (!pCreateInfo)
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        if (!dispatch.pInstanceDispatch->UserData.has())
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        auto& context = dispatch.pInstanceDispatch->UserData.cast<ReflexInstanceContextData>();

        auto info = *pCreateInfo;
        std::vector<const char*> extensions;
        if (info.enabledExtensionCount)
            extensions.assign(info.ppEnabledExtensionNames, info.ppEnabledExtensionNames + info.enabledExtensionCount);

        auto requested = [&](std::string_view name) {
            return std::ranges::find(extensions, name) != extensions.end();
        };
        auto addExtension = [&](std::string_view name) {
            if (!requested(name))
                extensions.push_back(name.data());
        };

        // The application owns the swapchains and frame IDs on this device.
        if (requested(ll2))
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        uint32_t count = 0;
        if (dispatch.EnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, nullptr) != VK_SUCCESS)
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
        std::vector<VkExtensionProperties> properties(count);
        if (dispatch.EnumerateDeviceExtensionProperties(physicalDevice, nullptr, &count, properties.data()) != VK_SUCCESS)
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
        properties.resize(count);
        auto supports = [&](std::string_view name, uint32_t revision = 1) {
            return std::ranges::any_of(properties, [&](const auto& p) {
                return name == p.extensionName && p.specVersion >= revision;
            });
        };

        // Revision 2 of the original extension implements the device-scoped NVAPI contract directly.
        const bool native = supports(ll, 2);
        if (!native && (!supports(ll2, 2) || !requested(VK_KHR_SWAPCHAIN_EXTENSION_NAME)))
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        VkPhysicalDeviceProperties gpu;
        dispatch.GetPhysicalDeviceProperties(physicalDevice, &gpu);
        const bool coreTimeline = std::min(context.apiVersion, gpu.apiVersion) >= VK_API_VERSION_1_2;
        if (!coreTimeline && !supports(ts))
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        VkPhysicalDeviceTimelineSemaphoreFeatures timeline{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
        VkPhysicalDevicePresentIdFeaturesKHR presentId{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
        if (!native && injectFrameIDs && supports(pid))
            timeline.pNext = &presentId;
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &timeline};
        if (context.apiVersion >= VK_API_VERSION_1_1)
            dispatch.GetPhysicalDeviceFeatures2(physicalDevice, &features);
        else
            dispatch.GetPhysicalDeviceFeatures2KHR(physicalDevice, &features);
        if (!timeline.timelineSemaphore)
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);

        // Respect feature structures owned by the application; only prepend missing ones.
        auto vk12 = vkroots::FindInChain<VkPhysicalDeviceVulkan12Features>(info.pNext);
        auto appTimeline = vkroots::FindInChain<VkPhysicalDeviceTimelineSemaphoreFeatures>(info.pNext);
        if ((vk12 && !vk12->timelineSemaphore) || (appTimeline && !appTimeline->timelineSemaphore))
            return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
        timeline.pNext = nullptr;
        if (!vk12 && !appTimeline)
            ::AddToChain(&info, &timeline);
        if (!coreTimeline)
            addExtension(ts);

        if (native) {
            addExtension(ll);
        } else {
            // low_latency2 requires present_id or present_id2 even without frame ID injection.
            if (supports(pid))
                addExtension(pid);
            else if (injectFrameIDs || !requested("VK_KHR_present_id2")) {
                return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
            }
            if (injectFrameIDs) {
                auto appPresentId = vkroots::FindInChain<VkPhysicalDevicePresentIdFeaturesKHR>(info.pNext);
                if (!presentId.presentId || (appPresentId && !appPresentId->presentId))
                    return dispatch.CreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
                if (!appPresentId)
                    ::AddToChain(&info, &presentId);
            }
            std::erase_if(extensions, [](const char* name) { return name == ll; });
            addExtension(ll2);
        }

        info.ppEnabledExtensionNames = extensions.data();
        info.enabledExtensionCount = extensions.size();

        auto vr = dispatch.CreateDevice(physicalDevice, &info, pAllocator, pDevice);

        if (vr != VK_SUCCESS)
            return vr;

        if (!native) {
            auto& data = vkroots::LookupDispatch(*pDevice)->UserData;
            data.emplace<ReflexDeviceContextData>();
            data.cast<ReflexDeviceContextData>().coreTimeline = coreTimeline;
        }

        INFO("Using %s Reflex implementation (%s/%s)", native ? "native" : "swapchain",
            context.applicationName.c_str(), context.engineName.c_str());
        return VK_SUCCESS;
    }
};

struct VkDeviceOverrides {
    static VkResult CreateSwapchainKHR(
        const vkroots::VkDeviceDispatch& dispatch,
        VkDevice device,
        const VkSwapchainCreateInfoKHR* pCreateInfo,
        const VkAllocationCallbacks* pAllocator,
        VkSwapchainKHR* pSwapchain) {
        if (!dispatch.UserData)
            return dispatch.CreateSwapchainKHR(device, pCreateInfo, pAllocator, pSwapchain);

        auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
        auto info = *pCreateInfo;

        auto swapchainLatencyCreateInfo = VkSwapchainLatencyCreateInfoNV{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV,
            .pNext = info.pNext,
            .latencyModeEnable = VK_TRUE,
        };

        auto requestedLatency = vkroots::FindInChain<VkSwapchainLatencyCreateInfoNV>(info.pNext);
        if (!requestedLatency)
            info.pNext = &swapchainLatencyCreateInfo;

        std::scoped_lock lock(context.mutex);
        // Vulkan retires oldSwapchain even if creating the replacement fails.
        std::erase(context.swapchains, info.oldSwapchain);
        if (context.configuredSwapchain == info.oldSwapchain)
            context.configuredSwapchain = VK_NULL_HANDLE;
        auto vr = dispatch.CreateSwapchainKHR(device, &info, pAllocator, pSwapchain);
        if (vr != VK_SUCCESS || (requestedLatency && !requestedLatency->latencyModeEnable))
            return vr;

        try {
            context.swapchains.push_back(*pSwapchain);
        } catch (const std::bad_alloc&) {
            dispatch.DestroySwapchainKHR(device, *pSwapchain, pAllocator);
            *pSwapchain = VK_NULL_HANDLE;
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        context.markers = {};
        if ((vr = context.applySleepMode(dispatch, device)) != VK_SUCCESS) {
            context.swapchains.pop_back();
            dispatch.DestroySwapchainKHR(device, *pSwapchain, pAllocator);
            *pSwapchain = VK_NULL_HANDLE;
        }
        return vr;
    }

    static void DestroySwapchainKHR(
        const vkroots::VkDeviceDispatch& dispatch,
        VkDevice device,
        VkSwapchainKHR swapchain,
        const VkAllocationCallbacks* pAllocator) {
        if (dispatch.UserData) {
            auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
            std::scoped_lock lock(context.mutex);
            if (std::erase(context.swapchains, swapchain))
                context.markers = {};
            if (context.configuredSwapchain == swapchain)
                context.configuredSwapchain = VK_NULL_HANDLE;
            // A previously ambiguous device may now have a single remaining swapchain.
            context.applySleepMode(dispatch, device);
        }
        dispatch.DestroySwapchainKHR(device, swapchain, pAllocator);
    }

    static VkResult WaitSemaphores(
        const vkroots::VkDeviceDispatch& dispatch,
        VkDevice device,
        const VkSemaphoreWaitInfo* pWaitInfo,
        uint64_t timeout) {
        return ::WaitSemaphores(&vkroots::VkDeviceDispatch::WaitSemaphores, dispatch, device, pWaitInfo, timeout);
    }

    static VkResult WaitSemaphoresKHR(
        const vkroots::VkDeviceDispatch& dispatch,
        VkDevice device,
        const VkSemaphoreWaitInfoKHR* pWaitInfo,
        uint64_t timeout) {
        return ::WaitSemaphores(&vkroots::VkDeviceDispatch::WaitSemaphoresKHR, dispatch, device, pWaitInfo, timeout);
    }

    static VkResult QueueSubmit(
        const vkroots::VkQueueDispatch& dispatch,
        VkQueue queue,
        uint32_t submitCount,
        const VkSubmitInfo* pSubmits,
        VkFence fence) {
        if (!injectSubmitFrameIDs)
            return dispatch.QueueSubmit(queue, submitCount, pSubmits, fence);

        if (!dispatch.pDeviceDispatch->UserData)
            return dispatch.QueueSubmit(queue, submitCount, pSubmits, fence);

        if (pSubmits && submitCount) {
            uint64_t id = ::GetQueueFrameId(dispatch, false);

            TRACE("(%p, %" PRIu32 ", %p, %p) frameID = %" PRIu64,
                queue, submitCount, pSubmits, fence, id);

            if (id) {
                auto submitInfos = std::vector<VkSubmitInfo>{
                    pSubmits,
                    pSubmits + submitCount,
                };

                auto latencySubmissionPresentIds = std::vector<VkLatencySubmissionPresentIdNV>{submitCount};

                for (auto i = 0u; i < submitCount; ++i) {
                    if (vkroots::FindInChain<VkLatencySubmissionPresentIdNV>(submitInfos[i].pNext))
                        continue;
                    auto info = &latencySubmissionPresentIds[i];

                    info->sType = VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV;
                    info->pNext = std::exchange(submitInfos[i].pNext, info);
                    info->presentID = id;
                }

                return dispatch.QueueSubmit(queue, submitCount, submitInfos.data(), fence);
            }
        }

        return dispatch.QueueSubmit(queue, submitCount, pSubmits, fence);
    }

    static VkResult QueueSubmit2(
        const vkroots::VkQueueDispatch& dispatch,
        VkQueue queue,
        uint32_t submitCount,
        const VkSubmitInfo2* pSubmits,
        VkFence fence) {
        return ::QueueSubmit2(&vkroots::VkQueueDispatch::QueueSubmit2, dispatch, queue, submitCount, pSubmits, fence);
    }

    static VkResult QueueSubmit2KHR(
        const vkroots::VkQueueDispatch& dispatch,
        VkQueue queue,
        uint32_t submitCount,
        const VkSubmitInfo2KHR* pSubmits,
        VkFence fence) {
        return ::QueueSubmit2(&vkroots::VkQueueDispatch::QueueSubmit2KHR, dispatch, queue, submitCount, pSubmits, fence);
    }

    static VkResult QueuePresentKHR(
        const vkroots::VkQueueDispatch& dispatch,
        VkQueue queue,
        const VkPresentInfoKHR* pPresentInfo) {
        if (!injectPresentFrameIDs)
            return dispatch.QueuePresentKHR(queue, pPresentInfo);

        if (!dispatch.pDeviceDispatch->UserData)
            return dispatch.QueuePresentKHR(queue, pPresentInfo);

        if (pPresentInfo && pPresentInfo->pSwapchains && pPresentInfo->swapchainCount) {
            uint32_t i;
            VkSwapchainKHR activeSwapchain;
            uint64_t id = ::GetQueueFrameId(dispatch, true, &activeSwapchain);

            TRACE("(%p, %p) frameID = %" PRIu64,
                queue, pPresentInfo, id);

            if (!id)
                goto end;

            for (i = 0; i < pPresentInfo->swapchainCount; ++i) {
                if (pPresentInfo->pSwapchains[i] == activeSwapchain)
                    break;
            }

            if (i == pPresentInfo->swapchainCount)
                goto end;

            if (auto pid = vkroots::FindInChain<VkPresentIdKHR>(pPresentInfo->pNext)) {
                if (pid->swapchainCount <= i)
                    WARN("found VkPresentIdKHR with unexpected swapchain count (%" PRIu32 " <= %" PRIu32 ")", pid->swapchainCount, i);
                else if (!pid->pPresentIds)
                    WARN("found VkPresentIdKHR with NULL pPresentIds");
                else if (pid->pPresentIds[i] != id)
                    WARN("found VkPresentIdKHR (%" PRIu64 ") that does not match Reflex frame ID (%" PRIu64 ")", pid->pPresentIds[i], id);
            } else {
                std::vector<uint64_t> presentIds(pPresentInfo->swapchainCount);

                presentIds[i] = id;

                auto presentId = VkPresentIdKHR{
                    .sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR,
                    .pNext = pPresentInfo->pNext,
                    .swapchainCount = pPresentInfo->swapchainCount,
                    .pPresentIds = presentIds.data(),
                };

                auto info = *pPresentInfo;
                info.pNext = &presentId;

                return dispatch.QueuePresentKHR(queue, &info);
            }
        }

    end:
        return dispatch.QueuePresentKHR(queue, pPresentInfo);
    }

    static void QueueNotifyOutOfBandNV(
        const vkroots::VkQueueDispatch& dispatch,
        VkQueue queue,
        const VkOutOfBandQueueTypeInfoNV* pQueueTypeInfo) {
        if (!pQueueTypeInfo)
            return;

        TRACE("(%p, %p { %s })",
            queue, pQueueTypeInfo, vkroots::helpers::enumString(pQueueTypeInfo->queueType));

        dispatch.QueueNotifyOutOfBandNV(queue, pQueueTypeInfo);

        if (!injectFrameIDs || !dispatch.pDeviceDispatch->UserData)
            return;
        auto& deviceContext = dispatch.pDeviceDispatch->UserData.cast<ReflexDeviceContextData>();
        std::scoped_lock lock(deviceContext.mutex);

        if (!dispatch.UserData)
            dispatch.UserData.emplace<ReflexQueueContextData>();

        auto& context = dispatch.UserData.cast<ReflexQueueContextData>();

        switch (pQueueTypeInfo->queueType) {
            case VK_OUT_OF_BAND_QUEUE_TYPE_RENDER_NV:
                context.outOfBandRenderSubmit = true;
                break;
            case VK_OUT_OF_BAND_QUEUE_TYPE_PRESENT_NV:
                context.outOfBandPresent = true;
                break;
            default:
                break;
        }
    }
};

// Device-scoped calls are private to NVAPI. Applications calling NV_low_latency2
// continue down the normal dispatch chain with their own swapchain.
static VkResult VKAPI_CALL GetReflexSupportDXVK(VkDevice device) {
    return vkroots::LookupDispatch(device)->UserData ? VK_SUCCESS : VK_ERROR_EXTENSION_NOT_PRESENT;
}

static VkResult VKAPI_CALL SetLatencySleepModeDXVK(VkDevice device, const VkLatencySleepModeInfoNV* info) {
    auto& dispatch = *vkroots::LookupDispatch(device);
    if (!dispatch.UserData)
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
    std::scoped_lock lock(context.mutex);
    auto swapchain = context.activeSwapchain();
    if (swapchain) {
        auto vr = dispatch.SetLatencySleepModeNV(device, swapchain, info);
        if (vr != VK_SUCCESS)
            return vr;
    }
    context.configuredSwapchain = swapchain;
    context.latencySleepModeInfo = *info;
    context.latencySleepModeInfo.pNext = nullptr;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL LatencySleepDXVK(VkDevice device, VkSemaphore semaphore, uint64_t value) {
    auto& dispatch = *vkroots::LookupDispatch(device);
    if (!dispatch.UserData)
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
    std::scoped_lock lock(context.mutex);
    if (auto swapchain = context.activeSwapchain()) {
        auto vr = context.applySleepMode(dispatch, device);
        if (vr != VK_SUCCESS)
            return vr;
        VkLatencySleepInfoNV info{VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV, nullptr, semaphore, value};
        return dispatch.LatencySleepNV(device, swapchain, &info);
    }
    VkSemaphoreSignalInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, nullptr, semaphore, value};
    return context.coreTimeline ? dispatch.SignalSemaphore(device, &signal) : dispatch.SignalSemaphoreKHR(device, &signal);
}

static void VKAPI_CALL SetLatencyMarkerDXVK(VkDevice device, const VkSetLatencyMarkerInfoNV* pLatencyMarkerInfo) {
    auto& dispatch = *vkroots::LookupDispatch(device);
    if (!dispatch.UserData)
        return;
    auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
    std::scoped_lock lock(context.mutex);
    if (auto swapchain = context.activeSwapchain())
        dispatch.SetLatencyMarkerNV(device, swapchain, pLatencyMarkerInfo);
    else
        return;

    if (!injectFrameIDs)
        return;

    switch (pLatencyMarkerInfo->marker) {
        case VK_LATENCY_MARKER_SIMULATION_START_NV:
            context.markers.simulation.id = pLatencyMarkerInfo->presentID;
            context.markers.simulation.ongoing = true;
            break;
        case VK_LATENCY_MARKER_SIMULATION_END_NV:
            context.markers.simulation.ongoing = false;
            break;
        case VK_LATENCY_MARKER_RENDERSUBMIT_START_NV:
            context.markers.renderSubmit.id = pLatencyMarkerInfo->presentID;
            context.markers.renderSubmit.ongoing = true;
            break;
        case VK_LATENCY_MARKER_RENDERSUBMIT_END_NV:
            context.markers.renderSubmit.ongoing = false;
            break;
        case VK_LATENCY_MARKER_PRESENT_START_NV:
            context.markers.present.id = pLatencyMarkerInfo->presentID;
            context.markers.present.ongoing = true;
            break;
        case VK_LATENCY_MARKER_PRESENT_END_NV:
            context.markers.present.ongoing = false;
            break;
        case VK_LATENCY_MARKER_INPUT_SAMPLE_NV:
            break;
        case VK_LATENCY_MARKER_TRIGGER_FLASH_NV:
            break;
        case VK_LATENCY_MARKER_OUT_OF_BAND_RENDERSUBMIT_START_NV:
            context.markers.outOfBandRenderSubmit.id = pLatencyMarkerInfo->presentID;
            context.markers.outOfBandRenderSubmit.ongoing = true;
            break;
        case VK_LATENCY_MARKER_OUT_OF_BAND_RENDERSUBMIT_END_NV:
            context.markers.outOfBandRenderSubmit.ongoing = false;
            break;
        case VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_START_NV:
            context.markers.outOfBandPresent.id = pLatencyMarkerInfo->presentID;
            context.markers.outOfBandPresent.ongoing = true;
            break;
        case VK_LATENCY_MARKER_OUT_OF_BAND_PRESENT_END_NV:
            context.markers.outOfBandPresent.ongoing = false;
            break;
        default:
            break;
    }
}

static void VKAPI_CALL GetLatencyTimingsDXVK(VkDevice device, VkGetLatencyMarkerInfoNV* info) {
    auto& dispatch = *vkroots::LookupDispatch(device);
    if (dispatch.UserData) {
        auto& context = dispatch.UserData.cast<ReflexDeviceContextData>();
        std::scoped_lock lock(context.mutex);
        if (auto swapchain = context.activeSwapchain()) {
            dispatch.GetLatencyTimingsNV(device, swapchain, info);
            return;
        }
    }
    info->timingCount = 0;
}

static PFN_vkVoidFunction GetReflexProc(const char* name) {
#define REFLEX_PROC(func) if (!strcmp(name, "vk" #func)) return reinterpret_cast<PFN_vkVoidFunction>(static_cast<PFN_vk##func>(&func))
    REFLEX_PROC(GetReflexSupportDXVK);
    REFLEX_PROC(SetLatencySleepModeDXVK);
    REFLEX_PROC(LatencySleepDXVK);
    REFLEX_PROC(SetLatencyMarkerDXVK);
    REFLEX_PROC(GetLatencyTimingsDXVK);
#undef REFLEX_PROC
    return nullptr;
}

static PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr(VkDevice device, const char* name) {
    if (!strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&GetDeviceProcAddr);
    if (auto proc = GetReflexProc(name))
        return vkroots::LookupDispatch(device)->UserData ? proc : nullptr;
    if (!strcmp(name, "vkQueueNotifyOutOfBandNV")) {
        auto dispatch = vkroots::LookupDispatch(device);
        if (!dispatch->UserData)
            return dispatch->GetDeviceProcAddr(device, name);
    }
    return vkroots::GetDeviceProcAddr<VkInstanceOverrides, VkDeviceOverrides>(device, name);
}

static PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr(VkInstance instance, const char* name) {
    if (!strcmp(name, "vkGetInstanceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&GetInstanceProcAddr);
    if (!strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&GetDeviceProcAddr);
    if (instance) {
        if (auto proc = GetReflexProc(name))
            return proc;
    }
    return vkroots::GetInstanceProcAddr<VkInstanceOverrides, VkDeviceOverrides>(instance, name);
}

VK_LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL VKROOTS_NEGOTIATION_INTERFACE(VkNegotiateLayerInterface* info) {
    auto result = vkroots::NegotiateLoaderLayerInterfaceVersion<VkInstanceOverrides, VkDeviceOverrides>(info);
    if (result == VK_SUCCESS) {
        info->pfnGetDeviceProcAddr = GetDeviceProcAddr;
        info->pfnGetInstanceProcAddr = GetInstanceProcAddr;
    }
    return result;
}
