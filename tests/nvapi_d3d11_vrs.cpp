#include "nvapi_tests_private.h"
#include "mocks/d3d11_mocks.h"
#include "../src/interfaces/d3d11_vrs_interfaces.h"

using namespace trompeloeil;

namespace {
    class VrsContextMock final : public trompeloeil::mock_interface<ID3D11VkExtVrsContext> {
        MAKE_MOCK2(QueryInterface, HRESULT(REFIID, void**), override);
        MAKE_MOCK0(AddRef, ULONG(), override);
        MAKE_MOCK0(Release, ULONG(), override);
        IMPLEMENT_MOCK0(SupportsShadingRateImage);
        IMPLEMENT_MOCK3(CreateShadingRateView);
        IMPLEMENT_MOCK1(SetShadingRateView);
        IMPLEMENT_MOCK2(SetViewportShadingRates);
    };

    class VrsViewMock final : public trompeloeil::mock_interface<ID3D11VkExtVrsView> {
        MAKE_MOCK2(QueryInterface, HRESULT(REFIID, void**), override);
        MAKE_MOCK0(AddRef, ULONG(), override);
        MAKE_MOCK0(Release, ULONG(), override);
        IMPLEMENT_MOCK1(GetDevice);
        IMPLEMENT_MOCK3(GetPrivateData);
        IMPLEMENT_MOCK3(SetPrivateData);
        IMPLEMENT_MOCK2(SetPrivateDataInterface);
        IMPLEMENT_MOCK1(GetResource);
    };
}

TEST_CASE("D3D11 variable-rate shading", "[.d3d11]") {
    D3D11DxvkDeviceMock device;
    D3D11DxvkDeviceContextMock context;
    D3D11BufferMock resource;
    VrsContextMock vrs;
    VrsViewMock native;
    int deviceRefs = 0, contextRefs = 0, vrsRefs = 0, nativeRefs = 0;

    ALLOW_CALL(device, QueryInterface(_, _)).RETURN(E_NOINTERFACE);
    ALLOW_CALL(device, QueryInterface(__uuidof(ID3D11Device), _))
        .LR_SIDE_EFFECT(*_2 = static_cast<ID3D11Device*>(&device))
        .LR_SIDE_EFFECT(deviceRefs++).RETURN(S_OK);
    ALLOW_CALL(device, GetImmediateContext(_))
        .LR_SIDE_EFFECT(*_1 = static_cast<ID3D11DeviceContext*>(&context))
        .LR_SIDE_EFFECT(contextRefs++);
    ALLOW_CALL(device, Release()).LR_SIDE_EFFECT(deviceRefs--).RETURN(deviceRefs);
    ALLOW_CALL(context, QueryInterface(_, _)).RETURN(E_NOINTERFACE);
    ALLOW_CALL(context, QueryInterface(__uuidof(ID3D11VkExtVrsContext), _))
        .LR_SIDE_EFFECT(*_2 = static_cast<ID3D11VkExtVrsContext*>(&vrs))
        .LR_SIDE_EFFECT(vrsRefs++).RETURN(S_OK);
    ALLOW_CALL(context, Release()).LR_SIDE_EFFECT(contextRefs--).RETURN(contextRefs);
    ALLOW_CALL(vrs, Release()).LR_SIDE_EFFECT(vrsRefs--).RETURN(vrsRefs);
    ALLOW_CALL(vrs, SupportsShadingRateImage()).RETURN(TRUE);
    ALLOW_CALL(native, QueryInterface(_, _)).RETURN(E_NOINTERFACE);
    ALLOW_CALL(native, QueryInterface(__uuidof(ID3D11VkExtVrsView), _))
        .LR_SIDE_EFFECT(*_2 = static_cast<ID3D11VkExtVrsView*>(&native))
        .LR_SIDE_EFFECT(nativeRefs++).RETURN(S_OK);
    ALLOW_CALL(native, AddRef()).LR_SIDE_EFFECT(nativeRefs++).RETURN(nativeRefs);
    ALLOW_CALL(native, Release()).LR_SIDE_EFFECT(nativeRefs--).RETURN(nativeRefs);

    NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC desc{};
    desc.version = NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC_VER;
    desc.Format = DXGI_FORMAT_R8_UINT;
    desc.ViewDimension = NV_SRRV_DIMENSION_TEXTURE2D;
    desc.Texture2D.MipSlice = 2;
    ID3D11NvShadingRateResourceView* view = nullptr;
    auto d3dDevice = static_cast<ID3D11Device*>(&device);
    auto d3dContext = static_cast<ID3D11DeviceContext*>(&context);

    SECTION("caps reflect the device capability for both structure versions") {
        auto supported = GENERATE(FALSE, TRUE);
        ALLOW_CALL(vrs, SupportsShadingRateImage()).RETURN(supported);
        NV_D3D1x_GRAPHICS_CAPS_V1 caps1{};
        NV_D3D1x_GRAPHICS_CAPS caps2{};
        REQUIRE(NvAPI_D3D1x_GetGraphicsCapabilities(d3dDevice, NV_D3D1x_GRAPHICS_CAPS_VER1,
            reinterpret_cast<NV_D3D1x_GRAPHICS_CAPS*>(&caps1)) == NVAPI_OK);
        REQUIRE(NvAPI_D3D1x_GetGraphicsCapabilities(d3dDevice, NV_D3D1x_GRAPHICS_CAPS_VER2, &caps2) == NVAPI_OK);
        REQUIRE(caps1.bVariablePixelRateShadingSupported == !!supported);
        REQUIRE(caps2.bVariablePixelRateShadingSupported == !!supported);
        REQUIRE(caps2.bFastUAVClearSupported == 1);
    }

    SECTION("create preserves the public descriptor and COM identity") {
        desc.Format = GENERATE(DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_TYPELESS);
        desc.ViewDimension = GENERATE(NV_SRRV_DIMENSION_TEXTURE2D, NV_SRRV_DIMENSION_TEXTURE2DARRAY);
        if (desc.ViewDimension == NV_SRRV_DIMENSION_TEXTURE2DARRAY)
            desc.Texture2DArray = {2, 3, 4};
        REQUIRE_CALL(vrs, CreateShadingRateView(&resource, _, _))
            .LR_SIDE_EFFECT({
                REQUIRE(_2->Format == desc.Format);
                if (desc.ViewDimension == NV_SRRV_DIMENSION_TEXTURE2D) {
                    REQUIRE(_2->ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D);
                    REQUIRE(_2->Texture2D.MostDetailedMip == 2);
                    REQUIRE(_2->Texture2D.MipLevels == 1);
                } else {
                    REQUIRE(_2->ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY);
                    REQUIRE(_2->Texture2DArray.MostDetailedMip == 2);
                    REQUIRE(_2->Texture2DArray.MipLevels == 1);
                    REQUIRE(_2->Texture2DArray.FirstArraySlice == 3);
                    REQUIRE(_2->Texture2DArray.ArraySize == 4);
                }
                *_3 = static_cast<ID3D11VkExtVrsView*>(&native);
                nativeRefs++;
            }).RETURN(S_OK);
        REQUIRE(NvAPI_D3D11_CreateShadingRateResourceView(d3dDevice, &resource, &desc, &view) == NVAPI_OK);
        REQUIRE(view != nullptr);
        REQUIRE(nativeRefs == 1);
        NV_D3D11_SHADING_RATE_RESOURCE_VIEW_DESC copied{};
        REQUIRE(view->GetDesc(&copied) == S_OK);
        REQUIRE(memcmp(&copied, &desc, sizeof(desc)) == 0);
        REQUIRE(view->GetDesc(nullptr) == E_POINTER);

        IUnknown* identity = nullptr;
        REQUIRE(view->QueryInterface(__uuidof(IUnknown), reinterpret_cast<void**>(&identity)) == S_OK);
        REQUIRE(identity == static_cast<IUnknown*>(view));
        identity->Release();
        ID3D11View* base = nullptr;
        REQUIRE(view->QueryInterface(__uuidof(ID3D11View), reinterpret_cast<void**>(&base)) == S_OK);
        REQUIRE(base == static_cast<ID3D11View*>(view));
        base->Release();
        REQUIRE(view->QueryInterface(__uuidof(ID3D11View), nullptr) == E_POINTER);
        void* unrelated = view;
        REQUIRE(view->QueryInterface(__uuidof(ID3D11Buffer), &unrelated) == E_NOINTERFACE);
        REQUIRE(unrelated == nullptr);

        REQUIRE_CALL(vrs, SetShadingRateView(static_cast<ID3D11VkExtVrsView*>(&native))).RETURN(S_OK);
        REQUIRE(NvAPI_D3D11_RSSetShadingRateResourceView(d3dContext, view) == NVAPI_OK);
        REQUIRE(nativeRefs == 1);
        REQUIRE(view->Release() == 0);
        REQUIRE(nativeRefs == 0);
    }

    SECTION("view device-child methods delegate to the real resource view") {
        REQUIRE_CALL(vrs, CreateShadingRateView(&resource, _, _))
            .LR_SIDE_EFFECT(*_3 = static_cast<ID3D11VkExtVrsView*>(&native))
            .LR_SIDE_EFFECT(nativeRefs++).RETURN(S_OK);
        REQUIRE(NvAPI_D3D11_CreateShadingRateResourceView(d3dDevice, &resource, &desc, &view) == NVAPI_OK);
        ID3D11Device* owner = nullptr;
        ID3D11Resource* parent = nullptr;
        UINT size = sizeof(UINT);
        UINT data = 0x12345678;
        REQUIRE_CALL(native, GetDevice(&owner)).LR_SIDE_EFFECT(*_1 = d3dDevice);
        REQUIRE_CALL(native, GetResource(&parent)).LR_SIDE_EFFECT(*_1 = &resource);
        REQUIRE_CALL(native, GetPrivateData(__uuidof(IUnknown), &size, &data)).RETURN(DXGI_ERROR_NOT_FOUND);
        REQUIRE_CALL(native, SetPrivateData(__uuidof(IUnknown), size, &data)).RETURN(S_OK);
        REQUIRE_CALL(native, SetPrivateDataInterface(__uuidof(IUnknown), d3dDevice)).RETURN(S_OK);
        view->GetDevice(&owner);
        view->GetResource(&parent);
        REQUIRE(owner == d3dDevice);
        REQUIRE(parent == &resource);
        REQUIRE(view->GetPrivateData(__uuidof(IUnknown), &size, &data) == DXGI_ERROR_NOT_FOUND);
        REQUIRE(view->SetPrivateData(__uuidof(IUnknown), size, &data) == S_OK);
        REQUIRE(view->SetPrivateDataInterface(__uuidof(IUnknown), d3dDevice) == S_OK);
        view->Release();
    }

    SECTION("invalid create arguments clear the output and make no driver call") {
        auto which = GENERATE(0, 1, 2, 3, 4, 5, 6);
        if (which == 4) desc.version++;
        if (which == 5) desc.Format = DXGI_FORMAT_R32_UINT;
        if (which == 6) desc.ViewDimension = static_cast<NV_SRRV_DIMENSION>(0);
        view = reinterpret_cast<ID3D11NvShadingRateResourceView*>(uintptr_t(1));
        FORBID_CALL(vrs, CreateShadingRateView(_, _, _));
        REQUIRE(NvAPI_D3D11_CreateShadingRateResourceView(which == 0 ? nullptr : d3dDevice,
            which == 1 ? nullptr : &resource, which == 2 ? nullptr : &desc, which == 3 ? nullptr : &view) ==
            (which == 4 ? NVAPI_INCOMPATIBLE_STRUCT_VERSION : NVAPI_INVALID_ARGUMENT));
        if (which != 3)
            REQUIRE(view == nullptr);
    }

    SECTION("absent interfaces and unsupported hardware stay unsupported") {
        auto which = GENERATE(0, 1, 2);
        std::unique_ptr<expectation> unavailable;
        if (which == 0)
            unavailable = NAMED_ALLOW_CALL(device, QueryInterface(__uuidof(ID3D11Device), _)).RETURN(E_NOINTERFACE);
        else if (which == 1)
            unavailable = NAMED_ALLOW_CALL(context, QueryInterface(__uuidof(ID3D11VkExtVrsContext), _)).RETURN(E_NOINTERFACE);
        else
            unavailable = NAMED_ALLOW_CALL(vrs, SupportsShadingRateImage()).RETURN(FALSE);
        FORBID_CALL(vrs, CreateShadingRateView(_, _, _));
        REQUIRE(NvAPI_D3D11_CreateShadingRateResourceView(d3dDevice, &resource, &desc, &view) == NVAPI_NOT_SUPPORTED);
        REQUIRE(view == nullptr);
    }

    SECTION("driver creation failures propagate without leaking or returning a view") {
        auto hr = GENERATE(E_INVALIDARG, E_NOTIMPL, E_OUTOFMEMORY);
        REQUIRE_CALL(vrs, CreateShadingRateView(&resource, _, _)).RETURN(hr);
        REQUIRE(NvAPI_D3D11_CreateShadingRateResourceView(d3dDevice, &resource, &desc, &view) ==
            (hr == E_INVALIDARG ? NVAPI_INVALID_ARGUMENT : hr == E_NOTIMPL ? NVAPI_NOT_SUPPORTED : NVAPI_ERROR));
        REQUIRE(view == nullptr);
    }

    SECTION("null view restores defaults on the supplied context") {
        REQUIRE_CALL(vrs, SetShadingRateView(nullptr)).RETURN(S_OK);
        FORBID_CALL(device, GetImmediateContext(_));
        REQUIRE(NvAPI_D3D11_RSSetShadingRateResourceView(d3dContext, nullptr) == NVAPI_OK);
    }

    SECTION("foreign view is rejected without a downcast") {
        ALLOW_CALL(native, QueryInterface(__uuidof(ID3D11VkExtVrsView), _)).RETURN(E_NOINTERFACE);
        FORBID_CALL(vrs, SetShadingRateView(_));
        REQUIRE(NvAPI_D3D11_RSSetShadingRateResourceView(d3dContext,
            reinterpret_cast<ID3D11NvShadingRateResourceView*>(&native)) == NVAPI_INVALID_ARGUMENT);
    }

    SECTION("viewport palettes preserve all twelve rates for all sixteen viewports") {
        std::array<NV_D3D11_VIEWPORT_SHADING_RATE_DESC, NV_MAX_NUM_VIEWPORTS> palettes{};
        auto count = GENERATE(1u, 2u, 16u);
        auto disabled = GENERATE(false, true);
        for (UINT i = 0; i < count; i++) {
            palettes[i].enableVariablePixelShadingRate = !disabled || (i & 1);
            for (UINT j = 0; j < NV_MAX_PIXEL_SHADING_RATES; j++)
                palettes[i].shadingRateTable[j] = static_cast<NV_PIXEL_SHADING_RATE>((i + j) % 12);
        }
        NV_D3D11_VIEWPORTS_SHADING_RATE_DESC rates{NV_D3D11_VIEWPORTS_SHADING_RATE_DESC_VER, count, palettes.data()};
        FORBID_CALL(device, GetImmediateContext(_));
        REQUIRE_CALL(vrs, SetViewportShadingRates(count, _))
            .LR_SIDE_EFFECT({
                for (UINT i = 0; i < count; i++) {
                    REQUIRE(_2[i].Version == 1);
                    REQUIRE(_2[i].Enable == palettes[i].enableVariablePixelShadingRate);
                    for (UINT j = 0; j < NV_MAX_PIXEL_SHADING_RATES; j++)
                        REQUIRE(_2[i].Rates[j] == (palettes[i].enableVariablePixelShadingRate ?
                            palettes[i].shadingRateTable[j] : NV_PIXEL_X1_PER_RASTER_PIXEL));
                }
            }).RETURN(S_OK);
        REQUIRE(NvAPI_D3D11_RSSetViewportsPixelShadingRates(d3dContext, &rates) == NVAPI_OK);
    }

    SECTION("zero viewports disables globally and ignores the palette pointer") {
        NV_D3D11_VIEWPORTS_SHADING_RATE_DESC rates{NV_D3D11_VIEWPORTS_SHADING_RATE_DESC_VER, 0,
            reinterpret_cast<NV_D3D11_VIEWPORT_SHADING_RATE_DESC*>(uintptr_t(1))};
        REQUIRE_CALL(vrs, SetViewportShadingRates(0u, nullptr)).RETURN(S_OK);
        REQUIRE(NvAPI_D3D11_RSSetViewportsPixelShadingRates(d3dContext, &rates) == NVAPI_OK);
    }

    SECTION("invalid viewport arguments never reach DXVK") {
        auto which = GENERATE(0, 1, 2, 3, 4, 5, 6);
        NV_D3D11_VIEWPORT_SHADING_RATE_DESC palette{};
        palette.enableVariablePixelShadingRate = true;
        NV_D3D11_VIEWPORTS_SHADING_RATE_DESC rates{NV_D3D11_VIEWPORTS_SHADING_RATE_DESC_VER, 1, &palette};
        if (which == 2) rates.version++;
        if (which == 3) rates.numViewports = 17;
        if (which == 4) rates.pViewports = nullptr;
        if (which == 5) palette.shadingRateTable[0] = static_cast<NV_PIXEL_SHADING_RATE>(12);
        if (which == 6) palette.shadingRateTable[15] = static_cast<NV_PIXEL_SHADING_RATE>(-1);
        FORBID_CALL(vrs, SetViewportShadingRates(_, _));
        REQUIRE(NvAPI_D3D11_RSSetViewportsPixelShadingRates(which == 0 ? nullptr : d3dContext,
            which == 1 ? nullptr : &rates) == (which == 2 ? NVAPI_INCOMPATIBLE_STRUCT_VERSION : NVAPI_INVALID_ARGUMENT));
    }

    SECTION("unsupported contexts reject state changes") {
        ALLOW_CALL(vrs, SupportsShadingRateImage()).RETURN(FALSE);
        NV_D3D11_VIEWPORTS_SHADING_RATE_DESC rates{NV_D3D11_VIEWPORTS_SHADING_RATE_DESC_VER, 0, nullptr};
        FORBID_CALL(vrs, SetViewportShadingRates(_, _));
        FORBID_CALL(vrs, SetShadingRateView(_));
        REQUIRE(NvAPI_D3D11_RSSetViewportsPixelShadingRates(d3dContext, &rates) == NVAPI_NOT_SUPPORTED);
        REQUIRE(NvAPI_D3D11_RSSetShadingRateResourceView(d3dContext, nullptr) == NVAPI_NOT_SUPPORTED);
    }

    REQUIRE(deviceRefs == 0);
    REQUIRE(contextRefs == 0);
    REQUIRE(vrsRefs == 0);
    REQUIRE(nativeRefs == 0);
}
