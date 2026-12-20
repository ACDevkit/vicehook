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
std::vector<OverlayBlur> g_testBlurs;  // overlay.cpp's drawBlur list, which this test doesn't build
void overlayBlurRects(std::vector<OverlayBlur>* out) { *out = g_testBlurs; }
bool phoneScreenLayer(int) { return false; }  // overlay.cpp's (B14)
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
// one-pixel vertical stripes, black and white, over the whole back buffer; alpha 0, as a game's back buffer often has
void stripes(const VhPresent* p, void*) {
    const float black[4] = {0, 0, 0, 0}, white[4] = {1, 1, 1, 0};
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{static_cast<SIZE_T>(p->rtv)};
    auto* l = static_cast<ID3D12GraphicsCommandList*>(p->commandList);
    l->ClearRenderTargetView(rtv, black, 0, nullptr);
    std::vector<D3D12_RECT> cols;
    for (LONG x = 0; x < static_cast<LONG>(p->width); x += 2) cols.push_back({x, 0, x + 1, static_cast<LONG>(p->height)});
    l->ClearRenderTargetView(rtv, white, static_cast<UINT>(cols.size()), cols.data());
}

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


// WinMac-flash's four overlay exports, as the game's executable has them under WinMac's Metal mode: this test is the
// executable, so ViceHook finds these. They write down what they were handed.
struct WmVert { float x, y, u, v; uint32_t rgba; };
struct WmCmd { float x1, y1, x2, y2; uint64_t texture; uint32_t elems, idxOffset; int32_t vtxOffset; uint32_t pad; };
typedef void (*WmTickFn)(void*, void*, uint32_t, uint32_t);
WmTickFn g_wmTick;
int g_wmCreated, g_wmSubmits, g_wmLastCmds;
uint64_t g_wmLastTex, g_wmFreed;
uint32_t g_wmTexW, g_wmTexH, g_wmFirstPixel;
WmVert g_wmV0, g_wmV2;
extern "C" __declspec(dllexport) int winmac_overlay_register(WmTickFn tick, void*) {
    g_wmTick = tick;
    return 1;
}
extern "C" __declspec(dllexport) uint64_t winmac_overlay_create_texture(uint32_t w, uint32_t h, const uint8_t* px) {
    g_wmTexW = w, g_wmTexH = h, g_wmFirstPixel = px[0] | px[1] << 8 | px[2] << 16 | static_cast<uint32_t>(px[3]) << 24;
    return ++g_wmCreated + 100;
}
extern "C" __declspec(dllexport) void winmac_overlay_destroy_texture(uint64_t t) { g_wmFreed = t; }
extern "C" __declspec(dllexport) void winmac_overlay_submit(float, float, const WmVert* v, uint32_t, const uint16_t*,
                                                            uint32_t, const WmCmd* c, uint32_t n) {
    g_wmSubmits++, g_wmLastCmds = static_cast<int>(n);
    if (n) g_wmV0 = v[0], g_wmV2 = v[2], g_wmLastTex = c[0].texture;
}

int main() {
    MH_Initialize();  // ViceHook does it as it starts
    int id = presentRegister(red, nullptr);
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

    {  // drawBlur (B29): stripes under a blur over the left half turn grey there; the right half keeps them. No picture.
        presentUnregister(id);
        const int sid = presentRegister(stripes, nullptr);
        framePicture(nullptr, 0, 0, RECT{}, 0, 0);
        g_testBlurs = {{0, 0, 0.5f, 1, 4.f / 64}};
        i = sc->GetCurrentBackBufferIndex();
        sc->Present(0, 0);
        finish();
        px = readBack(sc, i, 64, 64);
        auto grey = [](uint32_t v) { const int g = (v >> 8) & 255; return g > 90 && g < 165; };
        const bool inside = grey(px[32 * 64 + 10]) && grey(px[32 * 64 + 11]) && grey(px[20 * 64 + 20]);
        const bool outside = px[32 * 64 + 50] == 0x00FFFFFF && px[32 * 64 + 51] == 0x00000000;
        char d[160];
        snprintf(d, sizeof(d), "drawBlur: stripes blurred grey inside the rectangle (%08X %08X), untouched outside (%08X %08X)",
                 px[32 * 64 + 10], px[32 * 64 + 11], px[32 * 64 + 50], px[32 * 64 + 51]);
        expect(inside && outside, d);
        g_testBlurs = {{0, 0, 0.5f, 1, 0.f}};
        i = sc->GetCurrentBackBufferIndex();
        sc->Present(0, 0);
        finish();
        px = readBack(sc, i, 64, 64);
        expect(px[32 * 64 + 10] == 0x00FFFFFF && px[32 * 64 + 11] == 0x00000000, "drawBlur of strength 0 leaves the frame as it is");
        g_testBlurs.clear();
        presentUnregister(sid);
        g_calls = 0;
        id = presentRegister(red, nullptr);
        framePicture(green.data(), 16, 16, RECT{8, 8, 24, 24}, 64, 64);
        i = sc->GetCurrentBackBufferIndex();
        sc->Present(0, 0);
        finish();
        g_calls = 1;  // the count the checks below go on from
    }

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

    // WinMac's Metal mode: the picture goes to WinMac as one straight-alpha RGBA texture under one rectangle
    winmacStart();
    expect(g_wmTick != nullptr, "WinMac: ViceHook registers its per-frame call when the executable has winmac_overlay_*");
    std::vector<uint32_t> half(16 * 16, 0x80008000);  // premultiplied: green at half alpha
    framePicture(half.data(), 16, 16, RECT{8, 8, 24, 24}, 64, 64);
    g_wmTick(nullptr, nullptr, 128, 128);
    expect(g_wmCreated == 1 && g_wmTexW == 16 && g_wmTexH == 16 && g_wmFirstPixel == 0x8000FF00,
           "WinMac: the picture goes up once, its colour no longer premultiplied (RGBA 00 FF 00 80)");
    expect(g_wmLastCmds == 1 && g_wmLastTex == 101 && g_wmV0.x == 16 && g_wmV0.y == 16 && g_wmV2.x == 48 && g_wmV2.y == 48,
           "WinMac: one rectangle with that texture, scaled to WinMac's viewport (8,8 to 24,24 of 64 is 16,16 to 48,48 of 128)");
    expect(frameInFrameNow(), "WinMac: while WinMac calls each frame, the overlay counts as in the game's frame");
    const int submits = g_wmSubmits;
    g_wmTick(nullptr, nullptr, 128, 128);
    expect(g_wmSubmits == submits && g_wmCreated == 1, "WinMac: an unchanged picture isn't sent again");
    framePicture(half.data(), 16, 16, RECT{8, 8, 24, 24}, 64, 64);
    g_wmTick(nullptr, nullptr, 128, 128);
    expect(g_wmCreated == 2 && g_wmLastTex == 102 && g_wmFreed == 101, "WinMac: a new picture replaces the texture, the old one freed after");
    framePicture(nullptr, 0, 0, RECT{}, 0, 0);
    g_wmTick(nullptr, nullptr, 128, 128);
    expect(g_wmLastCmds == 0 && g_wmFreed == 102, "WinMac: with nothing drawn, nothing is sent and the texture is freed");
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
