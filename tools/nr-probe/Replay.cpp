// SPDX-License-Identifier: GPL-3.0-only
// Offline, one title/eye per process. The public NGX loader selects the model.
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_defs_dlssnr.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
namespace {
constexpr char projectId[] = "6f373888-04fa-4d80-bdc4-13208eb3c70c";
constexpr auto shaderRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
using Texture = ComPtr<ID3D12Resource>;

void Check(HRESULT result, const char* what) {
    if (FAILED(result)) throw std::runtime_error(std::format("{}: HRESULT {:#x}", what, static_cast<unsigned>(result)));
}
void Ngx(NVSDK_NGX_Result result, const char* what) {
    if (NVSDK_NGX_FAILED(result)) throw std::runtime_error(std::format("{}: NGX {:#x}", what, static_cast<unsigned>(result)));
}

struct Gpu {
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 sequence{};

    Gpu() {
        ComPtr<IDXGIFactory1> factory;
        Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        for (UINT i = 0; ; ++i) {
            Check(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()), "find NVIDIA adapter");
            DXGI_ADAPTER_DESC1 d{};
            Check(adapter->GetDesc1(&d), "get adapter");
            if (d.VendorId == 0x10de && !(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
                std::printf("D3D12 adapter %ls\n", d.Description);
                break;
            }
        }
        D3D12_COMMAND_QUEUE_DESC q{};
        Check(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "create direct queue");
        Check(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)), "create allocator");
        Check(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create list");
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create fence");
    }

    void Submit() {
        Check(list->Close(), "close list");
        ID3D12CommandList* lists[]{list.Get()};
        queue->ExecuteCommandLists(1, lists);
        Check(queue->Signal(fence.Get(), ++sequence), "signal");
        Check(fence->SetEventOnCompletion(sequence, nullptr), "wait for GPU");
        Check(device->GetDeviceRemovedReason(), "GPU completion");
        Check(allocator->Reset(), "reset allocator");
        Check(list->Reset(allocator.Get(), nullptr), "reset list");
    }

    Texture Resource(D3D12_RESOURCE_DESC const& d, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        Texture r;
        Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)), "allocate resource");
        return r;
    }

    Texture Image(UINT w, UINT h, DXGI_FORMAT format, bool output = false) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w;
        d.Height = h;
        d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Format = format;
        if (output) d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return Resource(d, D3D12_HEAP_TYPE_DEFAULT, output ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COPY_DEST);
    }

    void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {r, 0, before, after};
        list->ResourceBarrier(1, &barrier);
    }

    // Each transfer retires before its staging buffer is released. Keep row
    // pitch separate from logical bytes, including non-aligned working sizes.
    void Transfer(ID3D12Resource* image, std::vector<unsigned char>& bytes, bool upload) {
        D3D12_TEXTURE_COPY_LOCATION texture{}, staging{};
        texture.pResource = image;
        texture.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        staging.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        UINT rows{};
        UINT64 stride{}, size{};
        auto desc = image->GetDesc();
        device->GetCopyableFootprints(&desc, 0, 1, 0, &staging.PlacedFootprint, &rows, &stride, &size);
        if (bytes.size() != rows * stride) throw std::runtime_error("unexpected texture layout");
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = size;
        d.Height = d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        auto buffer = Resource(d, upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK,
                               upload ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST);
        staging.pResource = buffer.Get();
        if (!upload) {
            list->CopyTextureRegion(&staging, 0, 0, 0, &texture, nullptr);
            Submit();
        }
        unsigned char* mapped{};
        Check(buffer->Map(0, nullptr, reinterpret_cast<void**>(&mapped)), "map staging");
        for (UINT y = 0; y < rows; ++y) {
            auto* gpu = mapped + staging.PlacedFootprint.Offset + size_t(y) * staging.PlacedFootprint.Footprint.RowPitch;
            auto* cpu = bytes.data() + y * stride;
            if (upload) std::memcpy(gpu, cpu, stride);
            else std::memcpy(cpu, gpu, stride);
        }
        buffer->Unmap(0, nullptr);
        if (upload) {
            list->CopyTextureRegion(&texture, 0, 0, 0, &staging, nullptr);
            Transition(image, D3D12_RESOURCE_STATE_COPY_DEST, shaderRead);
            Submit();
        }
    }
};

struct Header {
    std::array<char, 8> magic;
    unsigned width, height, preset, style, mask;
    float intensity, tone, structure, skin;
};
static_assert(sizeof(Header) == 44);

struct Pass {
    NVSDK_NGX_Parameter* params{};
    NVSDK_NGX_Handle* handle{};
    ~Pass() {
        if (handle) NVSDK_NGX_D3D12_ReleaseFeature(handle);
        if (params) NVSDK_NGX_D3D12_DestroyParameters(params);
    }
};

void Configure(NVSDK_NGX_Parameter& p, Header const& h) {
    for (auto name : {"Width", "OutWidth", "DLSSNR.Width", "DLSSNR.InputWidth", "DLSSNR.OutputWidth"}) p.Set(name, h.width);
    for (auto name : {"Height", "OutHeight", "DLSSNR.Height", "DLSSNR.InputHeight", "DLSSNR.OutputHeight"}) p.Set(name, h.height);
    p.Set("CreationNodeMask", 1U);
    p.Set("VisibilityNodeMask", 1U);
    p.Set("DLSSNR.ScalingRatio", 1.f);
    p.Set("DLSSNR.Scale", 1.f);
    p.Set("DLSSNR.Enabled", 1U);
    p.Set("DLSSNR.Hint.Render.Preset", h.preset);
    p.Set("DLSSNR.Intensity", h.intensity);
    p.Set("DLSSNR.LocalToneStrength", h.tone);
    p.Set("DLSSNR.LocalStructureStrength", h.structure);
    p.Set("DLSSNR.SkinStructureStrength", h.skin);
    p.Set("DLSSNR.ControlMask", static_cast<void*>(nullptr));
    p.Set("DLSSNR.UseAutoMask", h.mask);
    p.Set("DLSSNR.Style", h.style);
    p.Set("DLSSNR.UICorrection", 0U);
    for (std::string name : {"Color", "Output", "MVec", "Depth"}) {
        auto prefix = "DLSSNR." + name + "Subrect";
        p.Set((prefix + "BaseX").c_str(), 0U);
        p.Set((prefix + "BaseY").c_str(), 0U);
        p.Set((prefix + "Width").c_str(), h.width);
        p.Set((prefix + "Height").c_str(), h.height);
    }
    p.Set("DLSSNR.MVecScaleX", static_cast<float>(h.width));
    p.Set("DLSSNR.MVecScaleY", static_cast<float>(h.height));
    p.Set("DLSSNR.DepthInverted", 0U);
}

// Static cinema control. Each pass owns its own history. Each repeated frame
// begins with the unchanged game colour, never the previous frame's NR output.
void Replay(fs::path const& model, fs::path const& input, fs::path const& output) {
    std::ifstream in(input, std::ios::binary);
    in.exceptions(std::ios::badbit | std::ios::failbit);
    Header h{};
    in.read(reinterpret_cast<char*>(&h), sizeof(h));
    if (std::memcmp(h.magic.data(), "MEVRNR01", 8) || !h.width || !h.height || h.width > 16384 || h.height > 16384)
        throw std::runtime_error("invalid input header");
    size_t count = size_t(h.width) * h.height;
    if (fs::file_size(input) != sizeof(h) + count * 8) throw std::runtime_error("invalid colour plane size");
    if (!fs::is_regular_file(model / L"nvngx_dlssnr.dll") || fs::exists(output)) throw std::runtime_error("missing model or output already exists");
    Gpu gpu;
    auto color = gpu.Image(h.width, h.height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    std::vector<unsigned char> pixels(count * 8);
    in.read(reinterpret_cast<char*>(pixels.data()), pixels.size());
    gpu.Transfer(color.Get(), pixels, true);
    gpu.Transition(color.Get(), shaderRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
    std::vector<unsigned char> check(pixels.size());
    gpu.Transfer(color.Get(), check, false);
    if (check != pixels) throw std::runtime_error("GPU input round trip failed");
    gpu.Transition(color.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, shaderRead);
    gpu.Submit();
    std::printf("Exact colour upload and readback, %ux%u\n", h.width, h.height);

    NVSDK_NGX_FeatureCommonInfo info{};
    const wchar_t* paths[]{model.c_str()};
    info.PathListInfo = {paths, 1};
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};
    discovery.SDKVersion = NVSDK_NGX_Version_API;
    discovery.FeatureID = NVSDK_NGX_Feature_DLSSNR;
    discovery.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    discovery.Identifier.v.ProjectDesc = {projectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "MEVR"};
    discovery.ApplicationDataPath = L".";
    discovery.FeatureInfo = &info;
    NVSDK_NGX_FeatureRequirement requirements{};
    Ngx(NVSDK_NGX_D3D12_GetFeatureRequirements(gpu.adapter.Get(), &discovery, &requirements), "DLSS-NR discovery");
    if (requirements.FeatureSupported) throw std::runtime_error(std::format("unsupported NR flags {:#x}", unsigned(requirements.FeatureSupported)));
    Ngx(NVSDK_NGX_D3D12_Init_with_ProjectID(projectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "MEVR", L".", gpu.device.Get(), &info), "NGX init");
    struct Session { ID3D12Device* device; ~Session() { NVSDK_NGX_D3D12_Shutdown1(device); } } session{gpu.device.Get()};

    auto depth = gpu.Image(h.width, h.height, DXGI_FORMAT_R32_FLOAT);
    auto motion = gpu.Image(h.width, h.height, DXGI_FORMAT_R32G32_FLOAT);
    std::vector<unsigned char> flat(count * sizeof(float));
    float const farPlane = 1.f;
    for (size_t i = 0; i < count; ++i) std::memcpy(flat.data() + i * sizeof(float), &farPlane, sizeof(float));
    gpu.Transfer(depth.Get(), flat, true);
    std::fill(check.begin(), check.end(), 0);
    gpu.Transfer(motion.Get(), check, true);
    std::array<Texture, 3> targets;
    std::array<Pass, 3> passes{};
    for (size_t i = 0; i < passes.size(); ++i) {
        targets[i] = gpu.Image(h.width, h.height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
        auto& pass = passes[i];
        Ngx(NVSDK_NGX_D3D12_AllocateParameters(&pass.params), "allocate parameters");
        Configure(*pass.params, h);
        Ngx(NVSDK_NGX_D3D12_CreateFeature(gpu.list.Get(), discovery.FeatureID, pass.params, &pass.handle), "create NR pass");
        if (!pass.handle) throw std::runtime_error("missing NR feature handle");
        gpu.Submit();
    }
    for (unsigned frame = 0; frame < 4; ++frame) {
        for (size_t i = 0; i < passes.size(); ++i) {
            auto& pass = passes[i];
            if (frame) gpu.Transition(targets[i].Get(), shaderRead, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            pass.params->Set("DLSSNR.Color", i ? targets[i-1].Get() : color.Get());
            pass.params->Set("DLSSNR.Output", targets[i].Get());
            pass.params->Set("DLSSNR.Depth", depth.Get());
            pass.params->Set("DLSSNR.MVec", motion.Get());
            pass.params->Set("DLSSNR.Reset", frame == 0 ? 1U : 0U);
            Ngx(NVSDK_NGX_D3D12_EvaluateFeature(gpu.list.Get(), pass.handle, pass.params, nullptr), "evaluate NR pass");
            gpu.Transition(targets[i].Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, shaderRead);
            gpu.Submit();
            std::printf("Frame %u pass %zu complete\n", frame + 1, i + 1);
        }
    }
    gpu.Transition(targets.back().Get(), shaderRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
    gpu.Transfer(targets.back().Get(), check, false);
    std::ofstream out(output, std::ios::binary);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(reinterpret_cast<char const*>(check.data()), check.size());
    out.close();
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) { std::fputs("usage: mevr-nr-eye MODEL_DIRECTORY INPUT_FRAME OUTPUT_FP16\n", stderr); return 2; }
    try { Replay(fs::absolute(argv[1]), argv[2], argv[3]); return 0; }
    catch (std::exception const& ex) { std::fprintf(stderr, "%s\n", ex.what()); return 1; }
}
