#include "nvapi_tests_private.h"
#include "nvapi/default_test_environment.h"

using namespace trompeloeil;

namespace {
    struct MemorySnapshot {
        VkPhysicalDeviceMemoryProperties memory{};
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};

        static void VKAPI_CALL query(VkPhysicalDevice device, VkPhysicalDeviceMemoryProperties2* properties) {
            REQUIRE(properties->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2);
            auto budget = static_cast<VkPhysicalDeviceMemoryBudgetPropertiesEXT*>(properties->pNext);
            REQUIRE(budget->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT);
            auto snapshot = reinterpret_cast<MemorySnapshot*>(device);
            properties->memoryProperties = snapshot->memory;
            std::copy_n(snapshot->budget.heapBudget, VK_MAX_MEMORY_HEAPS, budget->heapBudget);
            std::copy_n(snapshot->budget.heapUsage, VK_MAX_MEMORY_HEAPS, budget->heapUsage);
        }
    };
}

TEST_CASE("D3D12 CPU-visible video memory", "[.d3d12]") {
    DefaultTestEnvironment env;
    auto defaults = env.ConfigureExpectations();
    D3D12Vkd3dDeviceMock device;
    auto d3d12 = static_cast<ID3D12Device*>(&device);
    NvU64 total = 91, available = 92;
    LUID luid{12, 4};
    MemorySnapshot snapshot;
    auto extensions = std::set<std::string>{VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME};
    auto instance = reinterpret_cast<VkInstance>(&env);
    auto physical = reinterpret_cast<VkPhysicalDevice>(&snapshot);

    ALLOW_CALL(*env.DXGIAdapter(), GetVulkanHandles(_, _)).LR_SIDE_EFFECT(*_1 = instance).LR_SIDE_EFFECT(*_2 = physical);
    ALLOW_CALL(*env.Vk(), GetDeviceExtensions(instance, physical)).LR_RETURN(extensions);
    ALLOW_CALL(*env.Vk(), GetPhysicalDeviceProperties2(instance, physical, _))
        .LR_SIDE_EFFECT(VkMock::ConfigureGetPhysicalDeviceProperties2(_3, [&luid](auto p) {
            memcpy(p.idProps->deviceLUID, &luid, sizeof(luid));
            p.idProps->deviceLUIDValid = VK_TRUE;
            p.driverProps->driverID = VK_DRIVER_ID_NVIDIA_PROPRIETARY;
        }));
#if defined(_MSC_VER)
    ALLOW_CALL(device, GetAdapterLuid()).LR_RETURN(luid);
#else
    ALLOW_CALL(device, GetAdapterLuid(_)).LR_SIDE_EFFECT(*_1 = luid).LR_RETURN(_1);
#endif

    SECTION("Invalid arguments and an uninitialized library leave outputs alone") {
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(nullptr, &total, &available) == NVAPI_INVALID_POINTER);
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, nullptr, &available) == NVAPI_INVALID_POINTER);
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, nullptr) == NVAPI_INVALID_POINTER);
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_API_NOT_INITIALIZED);
    }
    SECTION("A different adapter cannot satisfy the query") {
        REQUIRE(NvAPI_Initialize() == NVAPI_OK);
        luid.LowPart++;
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_NVIDIA_DEVICE_NOT_FOUND);
    }
    SECTION("A device without placement hints cannot advertise CPU-visible video memory") {
        REQUIRE(NvAPI_Initialize() == NVAPI_OK);
        REQUIRE_CALL(device, QueryInterface(__uuidof(ID3D12DXVKInteropDevice4), _)).RETURN(E_NOINTERFACE);
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_NOT_SUPPORTED);
    }
    SECTION("A missing memory budget leaves the outputs alone") {
        REQUIRE_CALL(device, QueryInterface(__uuidof(ID3D12DXVKInteropDevice4), _))
            .LR_SIDE_EFFECT(*_2 = static_cast<ID3D12DXVKInteropDevice4*>(&device)).RETURN(S_OK);
        REQUIRE_CALL(device, Release()).RETURN(0);
        extensions.erase(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        REQUIRE(NvAPI_Initialize() == NVAPI_OK);
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_NOT_SUPPORTED);
    }
    SECTION("Budget covers only mappable device-local heaps") {
        REQUIRE_CALL(device, QueryInterface(__uuidof(ID3D12DXVKInteropDevice4), _))
            .TIMES(3).LR_SIDE_EFFECT(*_2 = static_cast<ID3D12DXVKInteropDevice4*>(&device)).RETURN(S_OK);
        REQUIRE_CALL(device, Release()).TIMES(3).RETURN(0);
        ALLOW_CALL(*env.Vk(), GetInstanceProcAddr(instance, eq(std::string_view("vkGetPhysicalDeviceMemoryProperties2"))))
            .RETURN(reinterpret_cast<PFN_vkVoidFunction>(MemorySnapshot::query));
        REQUIRE(NvAPI_Initialize() == NVAPI_OK);

        auto& m = snapshot.memory;
        constexpr auto local = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
        constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        constexpr NvU64 GiB = 1ull << 30;
        m.memoryHeapCount = 4;
        m.memoryHeaps[0] = {32 * GiB, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        m.memoryHeaps[1] = {GiB / 4, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        m.memoryHeaps[2] = {64 * GiB, 0};
        m.memoryHeaps[3] = {8 * GiB, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
        m.memoryTypeCount = 2;
        m.memoryTypes[0] = {local, 0};
        m.memoryTypes[1] = {host, 2};
        CHECK(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_NOT_SUPPORTED);
        CHECK(total == 91);
        CHECK(available == 92);

        m.memoryTypeCount = 4;
        m.memoryTypes[2] = {local | host, 1};
        m.memoryTypes[3] = {local | host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, 1};
        snapshot.budget.heapBudget[0] = 31 * GiB;
        snapshot.budget.heapBudget[1] = GiB / 8;
        snapshot.budget.heapBudget[2] = 63 * GiB;
        snapshot.budget.heapUsage[1] = GiB / 16;
        REQUIRE(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_OK);
        CHECK(total == GiB / 8);
        CHECK(available == GiB / 16);

        m.memoryTypeCount = 5;
        m.memoryTypes[4] = {local | host, 3};
        snapshot.budget.heapBudget[3] = 7 * GiB;
        snapshot.budget.heapUsage[3] = 2 * GiB;
        snapshot.budget.heapUsage[1] = GiB;
        REQUIRE(NvAPI_D3D12_QueryCpuVisibleVidmem(d3d12, &total, &available) == NVAPI_OK);
        CHECK(total == 7 * GiB + GiB / 8);
        CHECK(available == 5 * GiB);
        return;
    }
    CHECK(total == 91);
    CHECK(available == 92);
}

TEST_CASE("D3D12 heap placement hint", "[.d3d12]") {
    DefaultTestEnvironment env;
    auto defaults = env.ConfigureExpectations();
    D3D12Vkd3dDeviceMock device;
    auto d3d12 = static_cast<ID3D12Device*>(&device);
    LUID luid{2, 1};
    ALLOW_CALL(*env.Vk(), GetPhysicalDeviceProperties2(_, _, _))
        .LR_SIDE_EFFECT(VkMock::ConfigureGetPhysicalDeviceProperties2(_3, [&luid](auto p) {
            memcpy(p.idProps->deviceLUID, &luid, sizeof(luid));
            p.idProps->deviceLUIDValid = VK_TRUE;
            p.driverProps->driverID = VK_DRIVER_ID_NVIDIA_PROPRIETARY;
        }));
#if defined(_MSC_VER)
    ALLOW_CALL(device, GetAdapterLuid()).LR_RETURN(luid);
#else
    ALLOW_CALL(device, GetAdapterLuid(_)).LR_SIDE_EFFECT(*_1 = luid).LR_RETURN(_1);
#endif
    REQUIRE(NvAPI_Initialize() == NVAPI_OK);

    D3D12_HEAP_DESC desc{};
    desc.SizeInBytes = 65536;
    desc.Properties.Type = D3D12_HEAP_TYPE_UPLOAD;
    NV_HEAP_PARAMS params{NV_HEAP_PARAMS_VER, NV_D3D12_HEAP_FLAG_CPUVISIBLE_VIDMEM};
    void* heap{};
    const auto& iid = __uuidof(ID3D12Heap);

    const D3D12_HEAP_PROPERTIES customUpload{D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, D3D12_MEMORY_POOL_L0, 1, 1};

    SECTION("Required pointers") {
        CHECK(NvAPI_D3D12_CreateHeap2(nullptr, &desc, &params, iid, &heap) == NVAPI_INVALID_POINTER);
        CHECK(NvAPI_D3D12_CreateHeap2(d3d12, nullptr, &params, iid, &heap) == NVAPI_INVALID_POINTER);
        CHECK(NvAPI_D3D12_CreateHeap2(d3d12, &desc, &params, iid, nullptr) == NVAPI_INVALID_POINTER);
    }
    SECTION("Forward the original descriptor and IID for an eligible hint") {
        if (GENERATE(false, true))
            desc.Properties = customUpload;
        REQUIRE_CALL(device, QueryInterface(__uuidof(ID3D12DXVKInteropDevice4), _))
            .LR_SIDE_EFFECT(*_2 = static_cast<ID3D12DXVKInteropDevice4*>(&device)).RETURN(S_OK);
        REQUIRE_CALL(device, Release()).RETURN(0);
        const auto hr = GENERATE(S_OK, E_OUTOFMEMORY, E_NOINTERFACE);
        REQUIRE_CALL(device, CreateCpuVisibleVidmemHeap(&desc, iid, &heap)).LR_RETURN(hr);
        CHECK(NvAPI_D3D12_CreateHeap2(d3d12, &desc, &params, iid, &heap) == (SUCCEEDED(hr) ? NVAPI_OK : NVAPI_ERROR));
    }
    SECTION("An older backend can ignore the hint") {
        if (GENERATE(false, true))
            desc.Properties = customUpload;
        REQUIRE_CALL(device, QueryInterface(__uuidof(ID3D12DXVKInteropDevice4), _)).RETURN(E_NOINTERFACE);
        REQUIRE_CALL(device, CreateHeap(&desc, iid, &heap)).RETURN(S_OK);
        CHECK(NvAPI_D3D12_CreateHeap2(d3d12, &desc, &params, iid, &heap) == NVAPI_OK);
    }
    SECTION("Other heaps and absent hints use ordinary CreateHeap") {
        const NV_HEAP_PARAMS noHint{NV_HEAP_PARAMS_VER, NV_D3D12_HEAP_FLAG_NONE};
        const D3D12_HEAP_PROPERTIES customReadback{D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_BACK, D3D12_MEMORY_POOL_L0, 1, 1};
        const D3D12_HEAP_PROPERTIES customGpuUpload{D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, D3D12_MEMORY_POOL_L1, 1, 1};
        const struct {
            const NV_HEAP_PARAMS* hint;
            D3D12_HEAP_PROPERTIES properties;
            D3D12_HEAP_FLAGS flags;
        } cases[] = {
            {nullptr, desc.Properties, D3D12_HEAP_FLAG_NONE},
            {&noHint, desc.Properties, D3D12_HEAP_FLAG_NONE},
            {&params, {D3D12_HEAP_TYPE_DEFAULT, {}, {}, 1, 1}, D3D12_HEAP_FLAG_NONE},
            {&params, {D3D12_HEAP_TYPE_READBACK, {}, {}, 1, 1}, D3D12_HEAP_FLAG_NONE},
            {&params, desc.Properties, D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER},
            {nullptr, customUpload, D3D12_HEAP_FLAG_NONE},
            {&noHint, customUpload, D3D12_HEAP_FLAG_NONE},
            {&params, customReadback, D3D12_HEAP_FLAG_NONE},
            {&params, customGpuUpload, D3D12_HEAP_FLAG_NONE},
            {&params, customUpload, D3D12_HEAP_FLAG_SHARED_CROSS_ADAPTER},
        };
        const auto hr = GENERATE(S_OK, E_INVALIDARG);
        for (const auto& c : cases) {
            desc.Properties = c.properties;
            desc.Flags = c.flags;
            REQUIRE_CALL(device, CreateHeap(&desc, iid, &heap)).LR_RETURN(hr);
            CHECK(NvAPI_D3D12_CreateHeap2(d3d12, &desc, c.hint, iid, &heap) == (SUCCEEDED(hr) ? NVAPI_OK : NVAPI_ERROR));
        }
    }
}
