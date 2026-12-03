// SPDX-License-Identifier: MIT
#include "../../src/interfaces/vkd3d-proton_interfaces.h"
#include <wrl/client.h>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "nvShaderExtnEnums.h"
#include "plain.h"
#include "warp.h"
#include "mixed.h"

using Microsoft::WRL::ComPtr;

static void check(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "Failed: %s\n", message);
        std::exit(1);
    }
}

int main(int argc, char** argv) {
    if (argc != 2)
        return 1;
    const bool full = !std::strcmp(argv[1], "full");
    const bool disabled = !std::strcmp(argv[1], "disabled");
    const bool legacy = !std::strcmp(argv[1], "legacy");
    check(full || disabled || legacy || !std::strcmp(argv[1], "default"), "unknown mode");
    SetEnvironmentVariableA("DXVK_NVAPI_D3D12_NV_SHADER_EXTN", full ? "1" : disabled ? "0" : nullptr);

    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapters1(0, &adapter)))
        return 77;
    DXGI_ADAPTER_DESC1 adapterDesc{};
    check(SUCCEEDED(adapter->GetDesc1(&adapterDesc)), "get adapter description");
    std::printf("Testing adapter %04x:%04x\n", adapterDesc.VendorId, adapterDesc.DeviceId);
    ComPtr<ID3D12Device> device;
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))))
        return 77;
    ComPtr<ID3D12DeviceExt4> backend;
    if (FAILED(device.As(&backend)))
        return 77;
    auto module = LoadLibraryA(sizeof(void*) == 8 ? "nvapi64.dll" : "nvapi.dll");
    check(module != nullptr, "load NVAPI");
    auto lookup = std::bit_cast<void*(__cdecl*)(unsigned)>(GetProcAddress(module, "nvapi_QueryInterface"));
    check(lookup != nullptr, "nvapi_QueryInterface");
    auto initialize = reinterpret_cast<decltype(&NvAPI_Initialize)>(lookup(0x0150e828));
    auto query = reinterpret_cast<decltype(&NvAPI_D3D12_IsNvShaderExtnOpCodeSupported)>(lookup(0x3dfacec8));
    auto global = reinterpret_cast<decltype(&NvAPI_D3D12_SetNvShaderExtnSlotSpace)>(lookup(0xac2dfeb5));
    auto local = reinterpret_cast<decltype(&NvAPI_D3D12_SetNvShaderExtnSlotSpaceLocalThread)>(lookup(0x43d867c0));
    auto create = reinterpret_cast<decltype(&NvAPI_D3D12_CreateComputePipelineState)>(lookup(0x2762deac));
    check(initialize && query && global && local && create && initialize() == NVAPI_OK, "initialize NVAPI");

    const bool lane = backend->IsNvShaderExtnOpCodeSupported(NV_EXTN_OP_GET_LANE_ID);
    const bool allowSlot = full || (!disabled && !legacy && lane);
    const auto expected = allowSlot ? NVAPI_OK : NVAPI_NO_IMPLEMENTATION;
    // Some games register the slot before they query any shader opcode.
    check(global(device.Get(), 127, 0) == expected, "register device slot before opcode query");
    for (unsigned op = 0; op <= 128; op++) {
        const bool warpOp = op == NV_EXTN_OP_GET_LANE_ID || op == NV_EXTN_OP_VOTE_ALL
            || op == NV_EXTN_OP_VOTE_ANY || op == NV_EXTN_OP_VOTE_BALLOT;
        bool supported = false;
        check(query(device.Get(), op, &supported) == NVAPI_OK, "opcode query");
        const bool advertised = (full || (allowSlot && warpOp)) && backend->IsNvShaderExtnOpCodeSupported(op);
        if (supported != advertised) {
            std::fprintf(stderr, "Opcode %u: got %d, expected %d\n", op, supported, advertised);
            return 1;
        }
    }

    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    D3D12_ROOT_SIGNATURE_DESC rootDesc{};
    rootDesc.NumParameters = 1;
    rootDesc.pParameters = &param;
    ComPtr<ID3DBlob> blob;
    check(SUCCEEDED(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)),
        "serialize root signature");
    ComPtr<ID3D12RootSignature> root;
    check(SUCCEEDED(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root))),
        "create root signature");
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root.Get();
    NVAPI_D3D12_PSO_SET_SHADER_EXTENSION_SLOT_DESC slot{};
    slot.baseVersion = NV_PSO_EXTENSION_DESC_VER_1;
    slot.psoExtension = NV_PSO_SET_SHADER_EXTENSION_SLOT_AND_SPACE;
    slot.version = NV_SET_SHADER_EXTENSION_SLOT_DESC_VER_1;
    slot.uavSlot = 127;
    const NVAPI_D3D12_PSO_EXTENSION_DESC* extension = &slot;
    ComPtr<ID3D12PipelineState> pso;
    const D3D12_SHADER_BYTECODE votes{warp, sizeof(warp)}, shuffle{mixed, sizeof(mixed)};
    const bool votesSupported = backend->IsNvShaderExtnOpCodeSupported(NV_EXTN_OP_VOTE_BALLOT);
    desc.CS = {plain, sizeof(plain)};
    check(create(device.Get(), &desc, 0, nullptr, &pso) == NVAPI_OK, "ordinary compute shader");

    // Shuffle support is independent of ballot support. Use the existing
    // unrestricted compiler path as the control for this particular device.
    ComPtr<ID3D12PipelineState> fullMixed;
    if (allowSlot && votesSupported) {
        ComPtr<ID3D12NvShaderPipelineDevice> unrestricted;
        check(SUCCEEDED(device.As(&unrestricted)), "unrestricted slot");
        desc.CS = shuffle;
        unrestricted->CreateComputePipelineStateWithSlot(&desc, 127, 0, &fullMixed);
    }
    auto checkShaders = [&](bool perPipeline) {
        auto accepts = [&](D3D12_SHADER_BYTECODE cs) {
            desc.CS = cs;
            pso.Reset();
            return perPipeline
                ? create(device.Get(), &desc, 1, &extension, &pso) == NVAPI_OK
                : SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso)));
        };
        if (!full || votesSupported) {
            check(accepts(votes) == votesSupported, "warp shader");
            check(accepts(shuffle) == (full && fullMixed), "warp shader containing a shuffle");
        }
    };
    if (allowSlot)
        checkShaders(false);
    check(global(device.Get(), UINT_MAX, 0) == expected, "clear device slot");
    check(local(device.Get(), 127, 0) == expected, "set thread slot");
    if (allowSlot)
        checkShaders(false);
    check(local(device.Get(), UINT_MAX, 0) == expected, "clear thread slot");
    if (allowSlot)
        checkShaders(true);
    else {
        desc.CS = votes;
        check(create(device.Get(), &desc, 1, &extension, &pso) == NVAPI_NO_IMPLEMENTATION, "per-pipeline slot disabled");
    }

    if (!full && fullMixed) {
        ComPtr<ID3DBlob> cached;
        check(SUCCEEDED(fullMixed->GetCachedBlob(&cached)), "get unrestricted PSO cache");
        desc.CS = shuffle;
        desc.CachedPSO = {cached->GetBufferPointer(), cached->GetBufferSize()};
        check(create(device.Get(), &desc, 1, &extension, pso.ReleaseAndGetAddressOf()) != NVAPI_OK && !pso,
            "reject unrestricted PSO cache on a warp slot");
    }
    std::printf("Passed %s shader slot checks\n", argv[1]);
    return 0;
}
