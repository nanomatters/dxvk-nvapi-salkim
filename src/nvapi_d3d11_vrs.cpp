#include "nvapi/nvapi_d3d11_vrs.h"
#include "util/util_statuscode.h"

#include <new>

using namespace dxvk;

namespace dxvk {
    Com<ID3D11VkExtVrsContext> GetVrsDeviceContext(IUnknown* device) {
        Com<ID3D11Device> d3d11Device;
        Com<ID3D11DeviceContext> context;
        Com<ID3D11VkExtVrsContext> vrs;
        if (device && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&d3d11Device)))) {
            d3d11Device->GetImmediateContext(&context);
            if (context != nullptr)
                context->QueryInterface(IID_PPV_ARGS(&vrs));
        }
        return vrs;
    }
}

namespace {
    const IID ShadingRateViewAccessId = {0x161d38e9, 0x298c, 0x4a19, {0xa4, 0x5a, 0x2d, 0xa3, 0xa3, 0x58, 0xa4, 0x11}};

    // This interface is local to NVAPI. Returning the native view explicitly
    // preserves COM identity on the public wrapper and avoids foreign downcasts.
    struct ShadingRateViewAccess : IUnknown {
        virtual IUnknown* STDMETHODCALLTYPE GetNativeView() = 0;
    };

    class ShadingRateView final : public ID3D11NvShadingRateResourceView, public ShadingRateViewAccess {
      public:
        ShadingRateView(Com<ID3D11VkExtVrsView>&& view, const NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC& desc)
            : m_view(std::move(view)), m_desc(desc) {}

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
            if (!object)
                return E_POINTER;
            *object = nullptr;
            if (iid == __uuidof(IUnknown) || iid == __uuidof(ID3D11DeviceChild) ||
                iid == __uuidof(ID3D11View) || iid == __uuidof(ID3D11NvShadingRateResourceView)) {
                *object = static_cast<ID3D11NvShadingRateResourceView*>(this);
                AddRef();
                return S_OK;
            }
            if (iid == ShadingRateViewAccessId) {
                *object = static_cast<ShadingRateViewAccess*>(this);
                AddRef();
                return S_OK;
            }
            return E_NOINTERFACE;
        }

        IUnknown* STDMETHODCALLTYPE GetNativeView() override { return m_view.ptr(); }

        ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
        ULONG STDMETHODCALLTYPE Release() override {
            ULONG refs = --m_refs;
            if (!refs)
                delete this;
            return refs;
        }

        void STDMETHODCALLTYPE GetDevice(ID3D11Device** device) override { m_view->GetDevice(device); }
        HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT* size, void* data) override {
            return m_view->GetPrivateData(guid, size, data);
        }
        HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT size, const void* data) override {
            return m_view->SetPrivateData(guid, size, data);
        }
        HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown* data) override {
            return m_view->SetPrivateDataInterface(guid, data);
        }
        void STDMETHODCALLTYPE GetResource(ID3D11Resource** resource) override { m_view->GetResource(resource); }
        HRESULT STDMETHODCALLTYPE GetDesc(NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC* desc) override {
            if (!desc)
                return E_POINTER;
            *desc = m_desc;
            return S_OK;
        }

      private:
        std::atomic<ULONG> m_refs{1};
        Com<ID3D11VkExtVrsView> m_view;
        NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC m_desc;
    };

    NvAPI_Status VrsResult(std::string_view name, HRESULT hr, bool& loggedOk, bool& loggedUnsupported, bool& loggedError) {
        if (SUCCEEDED(hr))
            return Ok(name, loggedOk);
        if (hr == E_INVALIDARG || hr == E_POINTER)
            return InvalidArgument(name);
        if (hr == E_NOTIMPL || hr == DXGI_ERROR_UNSUPPORTED)
            return NotSupported(name, loggedUnsupported);
        return Error(name, loggedError);
    }

    Com<ID3D11VkExtVrsContext> GetVrsContext(IUnknown* context) {
        Com<ID3D11VkExtVrsContext> vrs;
        if (context)
            context->QueryInterface(IID_PPV_ARGS(&vrs));
        return vrs;
    }
}

NVAPI_FUNCTION NvAPI_D3D11_CreateShadingRateResourceView(ID3D11Device* device, ID3D11Resource* resource,
        NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC* desc, ID3D11NvShadingRateResourceView** result) {
    static constexpr auto n = FUNC;
    thread_local bool loggedOk = false, loggedUnsupported = false, loggedError = false;
    if (log::tracing())
        log::trace(n, log::fmt::ptr(device), log::fmt::ptr(resource), log::fmt::ptr(desc), log::fmt::ptr(result));
    if (result)
        *result = nullptr;
    if (!device || !resource || !desc || !result)
        return InvalidArgument(n);
    if (desc->version != NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC_VER)
        return IncompatibleStructVersion(n, desc->version);
    if (desc->Format != DXGI_FORMAT_R8_UINT && desc->Format != DXGI_FORMAT_R8_TYPELESS)
        return InvalidArgument(n);

    D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
    viewDesc.Format = desc->Format;
    switch (desc->ViewDimension) {
        case NV_SRRV_DIMENSION_TEXTURE2D:
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            viewDesc.Texture2D = {desc->Texture2D.MipSlice, 1};
            break;
        case NV_SRRV_DIMENSION_TEXTURE2DARRAY:
            viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            viewDesc.Texture2DArray = {desc->Texture2DArray.MipSlice, 1,
                desc->Texture2DArray.FirstArraySlice, desc->Texture2DArray.ArraySize};
            break;
        default:
            return InvalidArgument(n);
    }

    auto vrs = GetVrsDeviceContext(device);
    if (vrs == nullptr || !vrs->SupportsShadingRateImage())
        return NotSupported(n, loggedUnsupported);
    Com<IUnknown> native;
    HRESULT hr = vrs->CreateShadingRateView(resource, &viewDesc, &native);
    if (FAILED(hr))
        return VrsResult(n, hr, loggedOk, loggedUnsupported, loggedError);
    Com<ID3D11VkExtVrsView> view;
    if (native == nullptr || FAILED(native->QueryInterface(IID_PPV_ARGS(&view))) || view == nullptr)
        return Error(n, loggedError);
    auto wrapper = new (std::nothrow) ShadingRateView(std::move(view), *desc);
    if (!wrapper)
        return Error(n, loggedError);
    *result = wrapper;
    return Ok(n, loggedOk);
}

NVAPI_FUNCTION NvAPI_D3D11_RSSetShadingRateResourceView(IUnknown* context, ID3D11NvShadingRateResourceView* view) {
    static constexpr auto n = FUNC;
    thread_local bool loggedOk = false, loggedUnsupported = false, loggedError = false;
    if (log::tracing())
        log::trace(n, log::fmt::ptr(context), log::fmt::ptr(view));
    if (!context)
        return InvalidArgument(n);
    auto vrs = GetVrsContext(context);
    if (vrs == nullptr || !vrs->SupportsShadingRateImage())
        return NotSupported(n, loggedUnsupported);
    Com<ShadingRateViewAccess> access;
    if (view && FAILED(view->QueryInterface(ShadingRateViewAccessId, reinterpret_cast<void**>(&access))))
        return InvalidArgument(n);
    return VrsResult(n, vrs->SetShadingRateView(access != nullptr ? access->GetNativeView() : nullptr),
        loggedOk, loggedUnsupported, loggedError);
}

NVAPI_FUNCTION NvAPI_D3D11_RSSetViewportsPixelShadingRates(IUnknown* context, NV_D3D11_VIEWPORTS_SHADING_RATE_DESC* desc) {
    static constexpr auto n = FUNC;
    thread_local bool loggedOk = false, loggedUnsupported = false, loggedError = false;
    if (log::tracing())
        log::trace(n, log::fmt::ptr(context), log::fmt::ptr(desc));
    if (!context || !desc)
        return InvalidArgument(n);
    if (desc->version != NV_D3D11_VIEWPORTS_SHADING_RATE_DESC_VER)
        return IncompatibleStructVersion(n, desc->version);
    if (desc->numViewports > NV_MAX_NUM_VIEWPORTS || (desc->numViewports && !desc->pViewports))
        return InvalidArgument(n);

    std::array<D3D11_VK_VIEWPORT_SHADING_RATE, NV_MAX_NUM_VIEWPORTS> rates{};
    for (UINT i = 0; i < desc->numViewports; i++) {
        rates[i].Version = 1;
        rates[i].Enable = desc->pViewports[i].enableVariablePixelShadingRate;
        for (UINT j = 0; j < NV_MAX_PIXEL_SHADING_RATES; j++) {
            auto rate = desc->pViewports[i].shadingRateTable[j];
            // A disabled viewport does not consume its palette.
            if (rates[i].Enable && (rate < NV_PIXEL_X0_CULL_RASTER_PIXELS || rate > NV_PIXEL_X1_PER_4X4_RASTER_PIXELS))
                return InvalidArgument(n);
            rates[i].Rates[j] = rates[i].Enable ? rate : NV_PIXEL_X1_PER_RASTER_PIXEL;
        }
    }
    auto vrs = GetVrsContext(context);
    if (vrs == nullptr || !vrs->SupportsShadingRateImage())
        return NotSupported(n, loggedUnsupported);
    return VrsResult(n, vrs->SetViewportShadingRates(desc->numViewports, desc->numViewports ? rates.data() : nullptr),
        loggedOk, loggedUnsupported, loggedError);
}
