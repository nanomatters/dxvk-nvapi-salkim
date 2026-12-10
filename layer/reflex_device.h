#pragma once

#include <vulkan/vulkan_core.h>

// Device-scoped interface between NVAPI and the optional Reflex layer.
// These signatures are also marshalled by Wine's winevk.xml.
using PFN_vkGetReflexSupportDXVK = VkResult (VKAPI_PTR *)(VkDevice);
using PFN_vkSetLatencySleepModeDXVK = VkResult (VKAPI_PTR *)(VkDevice, const VkLatencySleepModeInfoNV*);
using PFN_vkLatencySleepDXVK = VkResult (VKAPI_PTR *)(VkDevice, VkSemaphore, uint64_t);
using PFN_vkSetLatencyMarkerDXVK = void (VKAPI_PTR *)(VkDevice, const VkSetLatencyMarkerInfoNV*);
using PFN_vkGetLatencyTimingsDXVK = void (VKAPI_PTR *)(VkDevice, VkGetLatencyMarkerInfoNV*);
