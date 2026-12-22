#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iterator>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
constexpr UINT kWidth = 256;
constexpr UINT kHeight = 256;
constexpr UINT kThreadGroupSize = 8;
constexpr UINT kDescriptorCount = 3; // two SRVs, one UAV
constexpr UINT kRootConstantCount = 20; // float4x4 + four uints

struct WarpConstants {
    float targetClipToRenderedClip[16]{};
    std::uint32_t width = kWidth;
    std::uint32_t height = kHeight;
    std::uint32_t depthIsReversed = 0;
    std::uint32_t padding = 0;
};
static_assert(sizeof(WarpConstants) == kRootConstantCount * sizeof(std::uint32_t),
              "Root constants must exactly match the HLSL cbuffer layout.");

void checkHr(HRESULT hr, const char* operation)
{
    if (FAILED(hr)) {
        char message[256]{};
        std::snprintf(message, sizeof(message), "%s failed (HRESULT 0x%08X)",
                      operation, static_cast<unsigned>(hr));
        throw std::runtime_error(message);
    }
}

D3D12_HEAP_PROPERTIES heapProperties(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    props.CreationNodeMask = 1;
    props.VisibleNodeMask = 1;
    return props;
}

D3D12_RESOURCE_DESC textureDescription(DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Alignment = 0;
    desc.Width = kWidth;
    desc.Height = kHeight;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    desc.Flags = flags;
    return desc;
}

D3D12_RESOURCE_DESC bufferDescription(UINT64 bytes)
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment = 0;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    return desc;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

ComPtr<ID3D12Resource> createBuffer(ID3D12Device* device, D3D12_HEAP_TYPE heapType,
                                    UINT64 bytes, D3D12_RESOURCE_STATES initialState)
{
    ComPtr<ID3D12Resource> resource;
    const auto heap = heapProperties(heapType);
    const auto desc = bufferDescription(bytes);
    checkHr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                            initialState, nullptr, IID_PPV_ARGS(&resource)),
            "CreateCommittedResource(buffer)");
    return resource;
}

ComPtr<ID3D12Resource> createTexture(ID3D12Device* device, DXGI_FORMAT format,
                                     D3D12_RESOURCE_FLAGS flags,
                                     D3D12_RESOURCE_STATES initialState)
{
    ComPtr<ID3D12Resource> resource;
    const auto heap = heapProperties(D3D12_HEAP_TYPE_DEFAULT);
    const auto desc = textureDescription(format, flags);
    checkHr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                            initialState, nullptr, IID_PPV_ARGS(&resource)),
            "CreateCommittedResource(texture)");
    return resource;
}

struct TextureUpload {
    ComPtr<ID3D12Resource> staging;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 rowBytes = 0;
    UINT64 totalBytes = 0;
};

TextureUpload createTextureUpload(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc,
                                  const void* tightlyPackedData, UINT bytesPerPixel)
{
    TextureUpload upload;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &upload.footprint,
                                  &upload.rows, &upload.rowBytes, &upload.totalBytes);
    upload.staging = createBuffer(device, D3D12_HEAP_TYPE_UPLOAD, upload.totalBytes,
                                  D3D12_RESOURCE_STATE_GENERIC_READ);

    void* mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    checkHr(upload.staging->Map(0, &noRead, &mapped), "Map(upload texture)");
    auto* destination = static_cast<std::uint8_t*>(mapped) + upload.footprint.Offset;
    const auto* source = static_cast<const std::uint8_t*>(tightlyPackedData);
    const UINT64 tightRowBytes = static_cast<UINT64>(kWidth) * bytesPerPixel;
    for (UINT row = 0; row < upload.rows; ++row) {
        std::memcpy(destination + static_cast<std::size_t>(row) * upload.footprint.Footprint.RowPitch,
                    source + static_cast<std::size_t>(row) * tightRowBytes,
                    static_cast<std::size_t>(tightRowBytes));
    }
    const D3D12_RANGE noWrite{0, 0};
    upload.staging->Unmap(0, &noWrite);
    return upload;
}

ComPtr<ID3D12Device> createDevice(ComPtr<IDXGIAdapter1>& selectedAdapter)
{
    ComPtr<IDXGIFactory6> factory;
    checkHr(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");

    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT enumResult = factory->EnumAdapterByGpuPreference(
            index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
        if (enumResult == DXGI_ERROR_NOT_FOUND)
            break;
        checkHr(enumResult, "EnumAdapterByGpuPreference");

        DXGI_ADAPTER_DESC1 desc{};
        checkHr(adapter->GetDesc1(&desc), "GetDesc1");
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            continue;

        ComPtr<ID3D12Device> device;
        const HRESULT deviceResult = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                                                       IID_PPV_ARGS(&device));
        if (SUCCEEDED(deviceResult)) {
            selectedAdapter = adapter;
            std::wcout << L"D3D12 adapter: " << desc.Description << L"\n";
            std::wcout << L"Dedicated video memory: "
                       << (desc.DedicatedVideoMemory / (1024ull * 1024ull)) << L" MiB\n";
            return device;
        }
    }
    throw std::runtime_error("No hardware adapter supporting D3D12 feature level 11_0 was found.");
}

struct GpuContext {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    UINT64 fenceValue = 0;

    ~GpuContext() {
        if (fenceEvent)
            CloseHandle(fenceEvent);
    }

    void submitAndWait()
    {
        checkHr(list->Close(), "Close command list");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        const UINT64 value = ++fenceValue;
        checkHr(queue->Signal(fence.Get(), value), "Signal fence");
        if (fence->GetCompletedValue() < value) {
            checkHr(fence->SetEventOnCompletion(value, fenceEvent), "SetEventOnCompletion");
            const DWORD waitResult = WaitForSingleObject(fenceEvent, 30000);
            if (waitResult != WAIT_OBJECT_0)
                throw std::runtime_error("Timed out waiting for the D3D12 GPU.");
        }
    }

    void begin()
    {
        checkHr(allocator->Reset(), "Reset command allocator");
        checkHr(list->Reset(allocator.Get(), nullptr), "Reset command list");
    }
};

ComPtr<ID3D12RootSignature> createRootSignature(ID3D12Device* device)
{
    D3D12_DESCRIPTOR_RANGE ranges[2]{};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = 2;
    ranges[0].BaseShaderRegister = 0;
    ranges[0].RegisterSpace = 0;
    ranges[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    ranges[1].NumDescriptors = 1;
    ranges[1].BaseShaderRegister = 0;
    ranges[1].RegisterSpace = 0;
    ranges[1].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable.NumDescriptorRanges = 1;
    params[0].DescriptorTable.pDescriptorRanges = &ranges[0];
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &ranges[1];
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[2].Constants.ShaderRegister = 0;
    params[2].Constants.RegisterSpace = 0;
    params[2].Constants.Num32BitValues = kRootConstantCount;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = static_cast<UINT>(std::size(params));
    desc.pParameters = params;
    desc.NumStaticSamplers = 0;
    desc.pStaticSamplers = nullptr;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    const HRESULT serializeResult = D3D12SerializeRootSignature(
        &desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors);
    if (FAILED(serializeResult)) {
        if (errors && errors->GetBufferPointer())
            std::cerr << static_cast<const char*>(errors->GetBufferPointer()) << "\n";
        checkHr(serializeResult, "D3D12SerializeRootSignature");
    }

    ComPtr<ID3D12RootSignature> rootSignature;
    checkHr(device->CreateRootSignature(0, serialized->GetBufferPointer(),
                                        serialized->GetBufferSize(), IID_PPV_ARGS(&rootSignature)),
            "CreateRootSignature");
    return rootSignature;
}

ComPtr<ID3DBlob> compileWarpShader(const std::filesystem::path& shaderPath)
{
    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> errors;
    const UINT flags = D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
    const HRESULT result = D3DCompileFromFile(shaderPath.c_str(), nullptr,
                                               D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                               "WarpCS", "cs_5_0", flags, 0,
                                               &bytecode, &errors);
    if (FAILED(result)) {
        if (errors && errors->GetBufferPointer())
            std::cerr << static_cast<const char*>(errors->GetBufferPointer()) << "\n";
        checkHr(result, "D3DCompileFromFile(WarpCS, cs_5_0)");
    }
    return bytecode;
}

void createTextureViews(ID3D12Device* device, ID3D12DescriptorHeap* heap,
                        ID3D12Resource* color, ID3D12Resource* depth, ID3D12Resource* output)
{
    const UINT stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = heap->GetCPUDescriptorHandleForHeapStart();

    D3D12_SHADER_RESOURCE_VIEW_DESC colorSrv{};
    colorSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    colorSrv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    colorSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    colorSrv.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(color, &colorSrv, cpu);

    cpu.ptr += stride;
    D3D12_SHADER_RESOURCE_VIEW_DESC depthSrv{};
    depthSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    depthSrv.Format = DXGI_FORMAT_R32_FLOAT;
    depthSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    depthSrv.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(depth, &depthSrv, cpu);

    cpu.ptr += stride;
    D3D12_UNORDERED_ACCESS_VIEW_DESC outputUav{};
    outputUav.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    outputUav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(output, nullptr, &outputUav, cpu);
}

std::vector<float> readbackOutput(GpuContext& gpu, ID3D12Resource* output,
                                  ID3D12Resource* readback,
                                  const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint)
{
    gpu.begin();
    transition(gpu.list.Get(), output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
               D3D12_RESOURCE_STATE_COPY_SOURCE);

    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = output;
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    source.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = readback;
    destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destination.PlacedFootprint = footprint;
    gpu.list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);

    transition(gpu.list.Get(), output, D3D12_RESOURCE_STATE_COPY_SOURCE,
               D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    gpu.submitAndWait();

    const UINT64 totalFloats = static_cast<UINT64>(kWidth) * kHeight * 4;
    std::vector<float> pixels(static_cast<std::size_t>(totalFloats));
    void* mapped = nullptr;
    const D3D12_RANGE readRange{0, static_cast<SIZE_T>(footprint.Footprint.RowPitch) * kHeight};
    checkHr(readback->Map(0, &readRange, &mapped), "Map(readback)");
    const auto* base = static_cast<const std::uint8_t*>(mapped) + footprint.Offset;
    for (UINT y = 0; y < kHeight; ++y) {
        const auto* row = reinterpret_cast<const float*>(base +
            static_cast<std::size_t>(y) * footprint.Footprint.RowPitch);
        std::memcpy(pixels.data() + static_cast<std::size_t>(y) * kWidth * 4,
                    row, static_cast<std::size_t>(kWidth) * 4 * sizeof(float));
    }
    const D3D12_RANGE noWrite{0, 0};
    readback->Unmap(0, &noWrite);
    return pixels;
}

void dispatchWarp(GpuContext& gpu, ID3D12PipelineState* pipeline,
                  ID3D12RootSignature* rootSignature, ID3D12DescriptorHeap* heap,
                  UINT descriptorStride, const WarpConstants& constants)
{
    gpu.begin();
    ID3D12DescriptorHeap* heaps[] = {heap};
    gpu.list->SetDescriptorHeaps(1, heaps);
    gpu.list->SetComputeRootSignature(rootSignature);
    gpu.list->SetPipelineState(pipeline);

    const auto base = heap->GetGPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE uav = base;
    uav.ptr += static_cast<UINT64>(descriptorStride) * 2;
    gpu.list->SetComputeRootDescriptorTable(0, base);
    gpu.list->SetComputeRootDescriptorTable(1, uav);
    gpu.list->SetComputeRoot32BitConstants(2, kRootConstantCount, &constants, 0);
    gpu.list->Dispatch((kWidth + kThreadGroupSize - 1) / kThreadGroupSize,
                       (kHeight + kThreadGroupSize - 1) / kThreadGroupSize, 1);
    gpu.submitAndWait();
}

std::vector<float> makeTestColor()
{
    std::vector<float> color(static_cast<std::size_t>(kWidth) * kHeight * 4);
    for (UINT y = 0; y < kHeight; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * kWidth + x) * 4;
            color[i + 0] = static_cast<float>(x) / static_cast<float>(kWidth - 1);
            color[i + 1] = static_cast<float>(y) / static_cast<float>(kHeight - 1);
            color[i + 2] = static_cast<float>((x ^ y) & 255u) / 255.0f;
            color[i + 3] = 1.0f;
        }
    }
    return color;
}

void runSmokeTest(const std::filesystem::path& executableDirectory)
{
    ComPtr<IDXGIAdapter1> adapter;
    GpuContext gpu;
    gpu.device = createDevice(adapter);

    D3D12_FEATURE_DATA_SHADER_MODEL shaderModel{D3D_SHADER_MODEL_5_1};
    const HRESULT shaderModelResult = gpu.device->CheckFeatureSupport(
        D3D12_FEATURE_SHADER_MODEL, &shaderModel, sizeof(shaderModel));
    if (SUCCEEDED(shaderModelResult))
        std::cout << "Highest reported shader model: 0x" << std::hex
                  << static_cast<unsigned>(shaderModel.HighestShaderModel) << std::dec << "\n";
    std::cout << "Warp shader target: cs_5_0\n";

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    checkHr(gpu.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&gpu.queue)), "CreateCommandQueue");
    checkHr(gpu.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                               IID_PPV_ARGS(&gpu.allocator)), "CreateCommandAllocator");
    checkHr(gpu.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                          gpu.allocator.Get(), nullptr, IID_PPV_ARGS(&gpu.list)),
            "CreateCommandList");
    checkHr(gpu.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gpu.fence)), "CreateFence");
    gpu.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!gpu.fenceEvent)
        throw std::runtime_error("CreateEventW failed.");
    checkHr(gpu.list->Close(), "Close initial command list");

    const auto colorData = makeTestColor();
    std::vector<float> depthData(static_cast<std::size_t>(kWidth) * kHeight, 0.5f);
    auto color = createTexture(gpu.device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT,
                               D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    auto depth = createTexture(gpu.device.Get(), DXGI_FORMAT_R32_FLOAT,
                               D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    auto output = createTexture(gpu.device.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT,
                                D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    const auto colorUpload = createTextureUpload(gpu.device.Get(), textureDescription(DXGI_FORMAT_R32G32B32A32_FLOAT),
                                                 colorData.data(), sizeof(float) * 4);
    const auto depthUpload = createTextureUpload(gpu.device.Get(), textureDescription(DXGI_FORMAT_R32_FLOAT),
                                                 depthData.data(), sizeof(float));

    const auto colorDesc = color->GetDesc();
    const auto depthDesc = depth->GetDesc();
    (void)colorDesc;
    (void)depthDesc;
    gpu.begin();
    D3D12_TEXTURE_COPY_LOCATION colorDst{};
    colorDst.pResource = color.Get();
    colorDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION colorSrc{};
    colorSrc.pResource = colorUpload.staging.Get();
    colorSrc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    colorSrc.PlacedFootprint = colorUpload.footprint;
    gpu.list->CopyTextureRegion(&colorDst, 0, 0, 0, &colorSrc, nullptr);

    D3D12_TEXTURE_COPY_LOCATION depthDst{};
    depthDst.pResource = depth.Get();
    depthDst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION depthSrc{};
    depthSrc.pResource = depthUpload.staging.Get();
    depthSrc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    depthSrc.PlacedFootprint = depthUpload.footprint;
    gpu.list->CopyTextureRegion(&depthDst, 0, 0, 0, &depthSrc, nullptr);
    transition(gpu.list.Get(), color.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    transition(gpu.list.Get(), depth.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    gpu.submitAndWait();

    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = kDescriptorCount;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> descriptorHeap;
    checkHr(gpu.device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&descriptorHeap)),
            "CreateDescriptorHeap");
    createTextureViews(gpu.device.Get(), descriptorHeap.Get(), color.Get(), depth.Get(), output.Get());
    const UINT descriptorStride = gpu.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    const auto shaderPath = executableDirectory / L"shaders" / L"warp.hlsl";
    const auto shader = compileWarpShader(shaderPath);
    const auto rootSignature = createRootSignature(gpu.device.Get());
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
    pipelineDesc.pRootSignature = rootSignature.Get();
    pipelineDesc.CS.pShaderBytecode = shader->GetBufferPointer();
    pipelineDesc.CS.BytecodeLength = shader->GetBufferSize();
    ComPtr<ID3D12PipelineState> pipeline;
    checkHr(gpu.device->CreateComputePipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)),
            "CreateComputePipelineState");

    D3D12_PLACED_SUBRESOURCE_FOOTPRINT readbackFootprint{};
    UINT readbackRows = 0;
    UINT64 readbackRowBytes = 0;
    UINT64 readbackBytes = 0;
    const D3D12_RESOURCE_DESC outputDesc = output->GetDesc();
    gpu.device->GetCopyableFootprints(&outputDesc, 0, 1, 0, &readbackFootprint,
                                      &readbackRows, &readbackRowBytes, &readbackBytes);
    auto readback = createBuffer(gpu.device.Get(), D3D12_HEAP_TYPE_READBACK,
                                 readbackBytes, D3D12_RESOURCE_STATE_COPY_DEST);

    WarpConstants identity{};
    const float identityMatrix[16] = {
        1, 0, 0, 0,
        0, 1, 0, 0,
        0, 0, 1, 0,
        0, 0, 0, 1
    };
    std::copy(std::begin(identityMatrix), std::end(identityMatrix), identity.targetClipToRenderedClip);
    identity.width = kWidth;
    identity.height = kHeight;
    dispatchWarp(gpu, pipeline.Get(), rootSignature.Get(), descriptorHeap.Get(), descriptorStride, identity);
    const auto identityResult = readbackOutput(gpu, output.Get(), readback.Get(), readbackFootprint);

    float identityMaxError = 0.0f;
    for (std::size_t i = 0; i < colorData.size(); ++i)
        identityMaxError = std::max(identityMaxError, std::abs(identityResult[i] - colorData[i]));
    std::cout << "Identity-warp maximum absolute error: " << identityMaxError << "\n";
    if (identityMaxError > 1.0e-6f)
        throw std::runtime_error("Identity warp test failed.");

    WarpConstants translated = identity;
    translated.targetClipToRenderedClip[12] = 0.10f; // small horizontal clip-space displacement
    dispatchWarp(gpu, pipeline.Get(), rootSignature.Get(), descriptorHeap.Get(), descriptorStride, translated);
    const auto translatedResult = readbackOutput(gpu, output.Get(), readback.Get(), readbackFootprint);

    std::size_t changedPixels = 0;
    for (std::size_t pixel = 0; pixel < static_cast<std::size_t>(kWidth) * kHeight; ++pixel) {
        const std::size_t i = pixel * 4;
        if (std::abs(translatedResult[i] - colorData[i]) > 1.0e-5f ||
            std::abs(translatedResult[i + 1] - colorData[i + 1]) > 1.0e-5f ||
            std::abs(translatedResult[i + 2] - colorData[i + 2]) > 1.0e-5f)
            ++changedPixels;
    }
    std::cout << "Pixels changed by test reprojection: " << changedPixels << " / "
              << (static_cast<std::size_t>(kWidth) * kHeight) << "\n";
    if (changedPixels < (static_cast<std::size_t>(kWidth) * kHeight) / 10)
        throw std::runtime_error("Translated warp test did not move enough pixels.");

    std::cout << "PASS: D3D12 compute pipeline and cs_5_0 reprojection smoke test completed.\n";
}
} // namespace

int wmain(int argc, wchar_t** argv)
{
    try {
        const auto exePath = std::filesystem::absolute(argv[0]);
        const auto exeDirectory = exePath.parent_path();
        std::wcout << L"PascalFrameWarpLab 0.1.0 — independent D3D12 prototype\n";
        runSmokeTest(exeDirectory);
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "ERROR: " << error.what() << "\n";
        return 1;
    }
}
