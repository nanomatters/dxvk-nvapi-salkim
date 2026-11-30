#pragma once

#include "../nvapi_private.h"

struct D3D11_VK_VIEWPORT_SHADING_RATE {
    UINT Version;
    BOOL Enable;
    UINT Rates[16];
};

MIDL_INTERFACE("c4bbaaf0-e389-42ce-8905-f7949299a451")
ID3D11VkExtVrsView : public ID3D11View {};

MIDL_INTERFACE("a1f55d60-352c-4377-a030-4f8e7a2b0312")
ID3D11VkExtVrsContext : public IUnknown {
    virtual BOOL STDMETHODCALLTYPE SupportsShadingRateImage() = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateShadingRateView(
        ID3D11Resource* resource, const D3D11_SHADER_RESOURCE_VIEW_DESC* desc, IUnknown** view) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShadingRateView(IUnknown* view) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetViewportShadingRates(
        UINT count, const D3D11_VK_VIEWPORT_SHADING_RATE* rates) = 0;
};

#if defined(__GNUC__)
__CRT_UUID_DECL(ID3D11VkExtVrsView, 0xc4bbaaf0, 0xe389, 0x42ce, 0x89, 0x05, 0xf7, 0x94, 0x92, 0x99, 0xa4, 0x51);
__CRT_UUID_DECL(ID3D11VkExtVrsContext, 0xa1f55d60, 0x352c, 0x4377, 0xa0, 0x30, 0x4f, 0x8e, 0x7a, 0x2b, 0x03, 0x12);
// The SDK uses __declspec(uuid), which GCC does not consume.
__CRT_UUID_DECL(ID3D11NvShadingRateResourceView_V1, 0xe14be7f6, 0x8ff5, 0x4f5e, 0xb6, 0x3a, 0xad, 0x01, 0x6e, 0xb8, 0xfb, 0xe5);
#endif
