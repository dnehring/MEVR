// SPDX-License-Identifier: MIT
// Hardware check for a future NR backend. The producer and consumer use separate APIs on the same adapter.
// Feed with capture.py. All six inputs coexist until both eyes have come back to D3D11.
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <fcntl.h>
#include <io.h>
#include <array>
#include <cstdio>
#include <cstring>
#include <format>
#include <iostream>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
void Check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) throw std::runtime_error(std::format("{} failed ({:#x})", operation, static_cast<unsigned>(hr)));
}
void Read(void* destination, size_t bytes) {
    if (std::fread(destination, 1, bytes, stdin) != bytes) throw std::runtime_error("truncated capture");
}
struct Shared {
    ComPtr<ID3D12Resource> dx12;
    ComPtr<ID3D11Texture2D> dx11;
};
Shared MakeShared(ID3D12Device* d12, ID3D11Device5* d11, UINT w, UINT h, DXGI_FORMAT format) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = format;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED;
    Shared result;
    Check(d11->CreateTexture2D(&desc, nullptr, &result.dx11), "create shared D3D11 texture");
    ComPtr<IDXGIResource1> resource;
    Check(result.dx11.As(&resource), "get shared resource");
    HANDLE handle{};
    Check(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle), "export texture");
    auto hr = d12->OpenSharedHandle(handle, IID_PPV_ARGS(&result.dx12));
    CloseHandle(handle);
    Check(hr, "import texture");
    return result;
}
void Run() {
    _setmode(_fileno(stdin), _O_BINARY);
    std::array<UINT, 2> size{};
    Read(size.data(), sizeof(size));
    auto [w, h] = size;
    if (!w || !h || w > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || h > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        throw std::runtime_error("invalid capture dimensions");
    const size_t rowBytes = size_t(w) * 4; // RGBA8, R32F and RG16F all use four bytes per pixel
    ComPtr<ID3D11Device> base;
    ComPtr<ID3D11DeviceContext> context;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_SINGLETHREADED, nullptr, 0,
                            D3D11_SDK_VERSION, &base, nullptr, &context), "create D3D11 device");
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D11Device5> d11;
    ComPtr<ID3D11DeviceContext4> c11;
    ComPtr<ID3D12Device> d12;
    Check(base.As(&dxgi), "query DXGI device");
    Check(dxgi->GetAdapter(&adapter), "get game adapter");
    Check(base.As(&d11), "query D3D11 device5");
    Check(context.As(&c11), "query D3D11 context4");
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d12)), "create same-adapter D3D12 device");
    DXGI_ADAPTER_DESC desc{};
    Check(adapter->GetDesc(&desc), "describe adapter");
    std::wcout << desc.Description << L"\n";

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    Check(d12->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "create queue");
    Check(d12->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator)), "create allocator");
    Check(d12->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create command list");
    ComPtr<ID3D12Fence> f12;
    ComPtr<ID3D11Fence> f11;
    Check(d12->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&f12)), "create shared fence");
    HANDLE handle{};
    Check(d12->CreateSharedHandle(f12.Get(), nullptr, GENERIC_ALL, nullptr, &handle), "export fence");
    auto hr = d11->OpenSharedFence(handle, IID_PPV_ARGS(&f11));
    CloseHandle(handle);
    Check(hr, "import fence");

    struct Plane {
        Shared input, output;
        std::vector<BYTE> bytes;
    };
    std::array<Plane, 6> planes;
    constexpr std::array formats = { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16G16_FLOAT };
    for (size_t i = 0; i < planes.size(); ++i) {
        auto& p = planes[i];
        p.input = MakeShared(d12.Get(), d11.Get(), w, h, formats[i % 3]);
        p.output = MakeShared(d12.Get(), d11.Get(), w, h, formats[i % 3]);
        p.bytes.resize(rowBytes * h);
        Read(p.bytes.data(), p.bytes.size());
        c11->UpdateSubresource(p.input.dx11.Get(), 0, nullptr, p.bytes.data(), UINT(rowBytes), 0);
        // The copy queue promotes COMMON resources for the copy and decays them on completion.
        list->CopyResource(p.output.dx12.Get(), p.input.dx12.Get());
    }
    if (std::fgetc(stdin) != EOF || std::ferror(stdin)) throw std::runtime_error("unexpected trailing capture data or I/O error");
    Check(list->Close(), "close copy list");
    Check(c11->Signal(f11.Get(), 1), "signal producer");
    c11->Flush();
    Check(queue->Wait(f12.Get(), 1), "wait for producer");
    ID3D12CommandList* execute[] = { list.Get() };
    queue->ExecuteCommandLists(1, execute);
    Check(queue->Signal(f12.Get(), 2), "signal return");
    Check(c11->Wait(f11.Get(), 2), "wait for return");
    for (size_t i = 0; i < planes.size(); ++i) {
        auto& p = planes[i];
        D3D11_TEXTURE2D_DESC staging{};
        p.output.dx11->GetDesc(&staging);
        staging.Usage = D3D11_USAGE_STAGING;
        staging.BindFlags = staging.MiscFlags = 0;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> readback;
        Check(d11->CreateTexture2D(&staging, nullptr, &readback), "create validation readback");
        c11->CopyResource(readback.Get(), p.output.dx11.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(c11->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map returned texture");
        bool matches = true;
        for (UINT y = 0; matches && y < h; ++y)
            matches = std::memcmp(p.bytes.data() + y * rowBytes, static_cast<const BYTE*>(mapped.pData) + size_t(y) * mapped.RowPitch, rowBytes) == 0;
        c11->Unmap(readback.Get(), 0);
        if (!matches) throw std::runtime_error(std::format("returned eye {} plane {} differs", i / 3, i % 3));
    }
    std::wcout << L"Both eyes byte-exact after D3D11 -> D3D12 -> D3D11: " << w << L"x" << h
               << L", RGBA8 colour, R32F device depth and RG16F camera motion. No model evaluated.\n";
}
}
int main() {
    try { Run(); return 0; }
    catch (const std::exception& ex) { std::cerr << ex.what() << '\n'; return 1; }
}
