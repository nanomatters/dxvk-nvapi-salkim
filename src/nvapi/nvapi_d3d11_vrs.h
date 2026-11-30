#pragma once

#include "../interfaces/d3d11_vrs_interfaces.h"
#include "../util/com_pointer.h"

namespace dxvk {
    // Device-level creation and caps use the immediate context. State setters
    // query the supplied context directly, preserving deferred-context state.
    Com<ID3D11VkExtVrsContext> GetVrsDeviceContext(IUnknown* device);
}
