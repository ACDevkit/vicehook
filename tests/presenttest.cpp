// Offline check of the game's frame (src/present.cpp), no game: a D3D12 swap chain on WARP stands in for the game's.
// A presentRegister callback clears the back buffer red, the overlay's picture (a green square) is drawn over it, and
// the presented buffer is read back; then a resize, a callback that faults, and unregister.
//   presenttest.exe
#define VICEHOOK_BUILDING
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"
#include "../src/core.h"
#include <MinHook.h>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

void vhLog(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    printf("  log: ");
    vprintf(fmt, a);
    printf("\n");
    va_end(a);
}
void pluginFaultLater(HMODULE) {}
const std::wstring& vhDir() {
    static std::wstring d = [] {
        wchar_t t[MAX_PATH];
        GetTempPathW(MAX_PATH, t);
        return std::wstring(t) + L"vh-presenttest";
    }();
    return d;
}

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

int g_calls;
void red(const VhPresent* p, void*) {
    g_calls++;
    const float c[4] = {1, 0, 0, 1};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{static_cast<SIZE_T>(p->rtv)};
    static_cast<ID3D12GraphicsCommandList*>(p->commandList)->ClearRenderTargetView(rtv, c, 0, nullptr);
}
void faults(const VhPresent*, void*) { *static_cast<volatile int*>(nullptr) = 1; }

ID3D12Device* g_dev;
ID3D12CommandQueue* g_queue;
ID3D12Fence* g_fence;
UINT64 g_fenceValue;

void finish() {
    g_queue->Signal(g_fence, ++g_fenceValue);
    while (g_fence->GetCompletedValue() < g_fenceValue) Sleep(1);
}

// ViceFrame.png's pixels (BGRA as uint32) once it is written, within 3 s; empty if it never is
std::vector<uint32_t> readFrameShot(UINT* w, UINT* h) {
    const std::wstring path = vhDir() + L"\\ViceFrame.png";
    std::vector<uint32_t> px;
    IWICImagingFactory* wic = nullptr;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    for (int i = 0; i < 60 && px.empty(); i++, Sleep(50)) {
        IWICBitmapDecoder* dec = nullptr;
        IWICBitmapFrameDecode* fr = nullptr;
        if (SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
            SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(fr->GetSize(w, h))) {
            px.resize(static_cast<size_t>(*w) * *h);
            if (FAILED(fr->CopyPixels(nullptr, *w * 4, static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data()))))
                px.clear();
        }
        if (fr) fr->Release();
        if (dec) dec->Release();
    }
    wic->Release();
    return px;
}

// The pixels of back buffer I (BGRA as uint32), W x H
std::vector<uint32_t> readBack(IDXGISwapChain3* sc, UINT i, UINT w, UINT h) {
    ID3D12Resource* bb = nullptr;
    sc->GetBuffer(i, IID_PPV_ARGS(&bb));
    D3D12_RESOURCE_DESC d = bb->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 total = 0;
    g_dev->GetCopyableFootprints(&d, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, total, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                           D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ID3D12Resource* rb = nullptr;
    g_dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                   IID_PPV_ARGS(&rb));
    ID3D12CommandAllocator* a = nullptr;
    ID3D12GraphicsCommandList* l = nullptr;
    g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a));
    g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&l));
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {bb, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
    l->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{rb, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION src{bb, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    l->ResourceBarrier(1, &b);
    l->Close();
    ID3D12CommandList* ls = l;
    g_queue->ExecuteCommandLists(1, &ls);
    finish();
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    uint8_t* m = nullptr;
    rb->Map(0, nullptr, reinterpret_cast<void**>(&m));
    for (UINT y = 0; y < h; y++) memcpy(&px[static_cast<size_t>(y) * w], m + fp.Offset + y * fp.Footprint.RowPitch, w * 4);
    rb->Unmap(0, nullptr);
    l->Release(), a->Release(), rb->Release(), bb->Release();
    return px;
}
}  // namespace

int main() {
    MH_Initialize();  // ViceHook does it as it starts
    const int id = presentRegister(red, nullptr);
    expect(id > 0, "presentRegister hooks the swap chain's Present (found on a WARP swap chain)");

    IDXGIFactory4* f = nullptr;
    IDXGIAdapter* warp = nullptr;
    CreateDXGIFactory1(IID_PPV_ARGS(&f));
    f->EnumWarpAdapter(IID_PPV_ARGS(&warp));
    if (!warp || FAILED(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_dev)))) {
        printf("FAIL no D3D12 on WARP here\n");
        return 1;
    }
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    g_dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&g_queue));
    g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence));
    HWND w = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = 64, sd.Height = 64, sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM, sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, sd.BufferCount = 2, sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1* sc1 = nullptr;
    IDXGISwapChain3* sc = nullptr;
    f->CreateSwapChainForHwnd(g_queue, w, &sd, nullptr, nullptr, &sc1);
    sc1->QueryInterface(IID_PPV_ARGS(&sc));

    {  // the game runs its frame on the queue before it presents: that is how ViceHook knows the queue
        ID3D12CommandAllocator* a = nullptr;
        ID3D12GraphicsCommandList* l = nullptr;
        g_dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a));
        g_dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&l));
        l->Close();
        ID3D12CommandList* ls = l;
        g_queue->ExecuteCommandLists(1, &ls);
        finish();
        l->Release(), a->Release();
    }
    // The overlay's picture: a 16x16 green square at 8,8 of a 64x64 window
    std::vector<uint32_t> green(16 * 16, 0xFF00FF00);
    frameInFrameSetting(true);
    framePicture(green.data(), 16, 16, RECT{8, 8, 24, 24}, 64, 64);

    UINT i = sc->GetCurrentBackBufferIndex();
    sc->Present(0, 0);
    finish();
    auto px = readBack(sc, i, 64, 64);
    expect(g_calls == 1 && px[2 * 64 + 2] == 0xFFFF0000, "the callback's command list clears the back buffer (red)");
    expect(px[16 * 64 + 16] == 0xFF00FF00 && px[30 * 64 + 30] == 0xFFFF0000,
           "the overlay's picture is drawn over it where it belongs (green at 16,16, red outside)");
    expect(presentSeen() && frameInFrameNow(), "presentSeen, and the overlay goes in the frame (its window hidden)");

    CreateDirectoryW(vhDir().c_str(), nullptr);
    DeleteFileW((vhDir() + L"\\ViceFrame.png").c_str());
    const bool asked = frameShot();
    sc->Present(0, 0);
    finish();
    UINT fw = 0, fh = 0;
    const auto shotPx = readFrameShot(&fw, &fh);
    expect(asked && fw == 64 && fh == 64 && shotPx.size() == 64 * 64 && shotPx[16 * 64 + 16] == 0xFF00FF00 &&
               shotPx[2 * 64 + 2] == 0xFFFF0000,
           "frameshot: ViceFrame.png is the frame as presented, the overlay in it");

    i = sc->GetCurrentBackBufferIndex();
    DXGI_PRESENT_PARAMETERS pp{};
    sc1->Present1(0, 0, &pp);
    finish();
    px = readBack(sc, i, 64, 64);
    expect(g_calls == 3 && px[16 * 64 + 16] == 0xFF00FF00, "Present1 is drawn on too, once");

    expect(SUCCEEDED(sc->ResizeBuffers(0, 32, 32, DXGI_FORMAT_UNKNOWN, 0)),
           "ResizeBuffers works: ViceHook lets go of the back buffers first");
    i = sc->GetCurrentBackBufferIndex();
    sc->Present(0, 0);
    finish();
    px = readBack(sc, i, 32, 32);
    expect(px[8 * 32 + 8] == 0xFF00FF00 && px[1 * 32 + 1] == 0xFFFF0000 && px[14 * 32 + 14] == 0xFFFF0000,
           "after the resize the picture is scaled to the new back buffer (8,8 of 32 is 16,16 of 64)");

    framePicture(nullptr, 0, 0, RECT{}, 0, 0);
    i = sc->GetCurrentBackBufferIndex();
    sc->Present(0, 0);
    finish();
    px = readBack(sc, i, 32, 32);
    expect(px[8 * 32 + 8] == 0xFFFF0000, "with nothing drawn, nothing goes over the frame");

    const int bad = presentRegister(faults, nullptr);
    sc->Present(0, 0);
    finish();
    expect(bad > 0 && !presentUnregister(bad) && g_calls == 6, "a callback that faults is removed, the others still run");
    expect(presentUnregister(id), "presentUnregister");
    sc->Present(0, 0);
    finish();
    expect(g_calls == 6, "an unregistered callback isn't called");

    sc->Release(), sc1->Release(), g_fence->Release(), g_queue->Release(), g_dev->Release(), warp->Release(), f->Release();
    DestroyWindow(w);
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
