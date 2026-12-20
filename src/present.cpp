// Drawing in the game's own frame (sdk/inc/main.h, "The game's frame"). The swap chain's Present, Present1,
// ResizeBuffers and ResizeBuffers1 are hooked, found on a throwaway WARP swap chain of our own (dxgi.dll's code is the
// same for every swap chain). At each present, before the game's picture goes out:
//   - plugins' presentRegister callbacks get an open D3D12 command list with the back buffer as a render target;
//   - with ViceHook.ini [overlay] in_frame=1, the overlay's finished picture (overlay.cpp paints it as before, into
//     memory) is drawn over the back buffer through D3D11On12 and Direct2D, and its window stays hidden.
// The hook goes in only when one of those asks for it, so with the setting off and no plugin using it nothing changes.
// When no present is seen for 2 s (a layer whose swap chain isn't dxgi.dll's), the overlay window is used again.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <d2d1_3.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../sdk/inc/main.h"
#include "core.h"
#include <MinHook.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dxguid.lib")  // CLSID_D2D1GaussianBlur

namespace {

template <class T> void drop(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// ---- the overlay's picture, from overlay.cpp's thread
std::mutex g_picLock;
std::vector<uint32_t> g_pic;  // premultiplied BGRA, box size; empty: nothing drawn
int g_picCW, g_picCH;         // the game window's client size it was painted for
RECT g_picBox;                // where in that client area
uint64_t g_picSerial;
std::atomic<bool> g_inFrame{false};
std::atomic<ULONGLONG> g_lastPresent{0};

// ---- plugins' callbacks
struct Callback {
    int id;
    HMODULE module;
    VhPresentFn fn;
    void* ctx;
};
std::recursive_mutex g_cbLock;  // held while they run, so a reload waits for the frame's calls to end
std::vector<Callback> g_callbacks;
int g_nextId = 1;

// ---- per swap chain
struct Chain {
    IDXGISwapChain3* sc = nullptr;  // identity only, not held
    ID3D12CommandQueue* queue = nullptr;
    ID3D12Device* dev = nullptr;
    UINT buffers = 0, width = 0, height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    // plugins
    std::vector<ID3D12CommandAllocator*> alloc;
    std::vector<UINT64> allocDone;
    ID3D12GraphicsCommandList* list = nullptr;
    ID3D12Fence* fence = nullptr;
    UINT64 fenceNext = 1;
    HANDLE fenceEvent = nullptr;
    ID3D12DescriptorHeap* rtvHeap = nullptr;
    UINT rtvStep = 0;
    bool listBroken = false;
    // the overlay
    ID3D11Device* d11 = nullptr;
    ID3D11DeviceContext* c11 = nullptr;
    ID3D11On12Device* on12 = nullptr;
    ID2D1Factory1* d2f = nullptr;
    ID2D1Device* d2dev = nullptr;
    ID2D1DeviceContext* dc = nullptr;
    std::vector<ID3D11Resource*> wrapped;
    std::vector<ID2D1Bitmap1*> targets;
    ID2D1Bitmap* pic = nullptr;
    int picW = 0, picH = 0;
    // drawBlur: the parts of the back buffer under the blurs, copied (opaque), and the blur effect that draws them back
    ID3D11Texture2D* blurTex = nullptr;  // copied into with D3D11, read by Direct2D with its alpha ignored
    ID2D1Bitmap1* blurCopy = nullptr;
    ID2D1Effect* blurFx = nullptr;
    uint64_t picSerial = 0;
    bool overlayBroken = false;
    // frameshot
    ID3D12CommandAllocator* shotAlloc = nullptr;
    ID3D12GraphicsCommandList* shotList = nullptr;
};
std::mutex g_chainLock;
Chain g_chain;

void waitIdle(Chain& c) {
    if (!c.fence || !c.queue) return;
    const UINT64 v = c.fenceNext++;
    if (FAILED(c.queue->Signal(c.fence, v))) return;
    if (c.fence->GetCompletedValue() < v && SUCCEEDED(c.fence->SetEventOnCompletion(v, c.fenceEvent)))
        WaitForSingleObject(c.fenceEvent, 2000);
}

// What holds the back buffers (Direct2D's targets, the wrapped resources): let go before the swap chain resizes.
void dropBuffers(Chain& c) {
    if (c.dc) c.dc->SetTarget(nullptr);
    if (c.blurFx) c.blurFx->SetInput(0, nullptr);
    drop(c.blurCopy);
    drop(c.blurTex);
    for (auto*& t : c.targets) drop(t);
    for (auto*& w : c.wrapped) drop(w);
    c.targets.clear();
    c.wrapped.clear();
    if (c.c11) c.c11->ClearState(), c.c11->Flush();
    waitIdle(c);
    c.buffers = 0;
}

void dropChain(Chain& c) {
    dropBuffers(c);
    drop(c.pic);
    drop(c.blurFx);
    drop(c.dc);
    drop(c.d2dev);
    drop(c.d2f);
    drop(c.on12);
    drop(c.c11);
    drop(c.d11);
    drop(c.list);
    drop(c.shotList);
    drop(c.shotAlloc);
    for (auto*& a : c.alloc) drop(a);
    drop(c.rtvHeap);
    drop(c.fence);
    if (c.fenceEvent) CloseHandle(c.fenceEvent);
    drop(c.queue);
    drop(c.dev);
    c = Chain{};
}

// The direct queue that last ran command lists, on this thread and on any: the swap chain's queue can't be asked of
// it (its GetDevice gives the device), so it is the one the presenting thread used last, on the same device.
// shortcut: the queue on any thread is a raw pointer and could be gone; it is used only when the presenting thread ran
// none, and only once (attach holds it). Hook the factory's CreateSwapChain* if a layer ever trips on it.
thread_local ID3D12CommandQueue* t_lastQueue;
std::atomic<ID3D12CommandQueue*> g_lastQueue{nullptr};

// The swap chain's queue, device and buffers. False: not a D3D12 one, or its queue isn't known yet.
bool attach(Chain& c, IDXGISwapChain3* sc) {
    if (c.sc == sc && c.buffers) return true;
    if (c.sc != sc) {
        dropChain(c);
        ID3D12Device* dev = nullptr;
        if (FAILED(sc->GetDevice(IID_PPV_ARGS(&dev))) || !dev) return false;
        ID3D12CommandQueue* q = t_lastQueue ? t_lastQueue : g_lastQueue.load();
        ID3D12Device* qd = nullptr;
        const bool same = q && SUCCEEDED(q->GetDevice(IID_PPV_ARGS(&qd))) && qd == dev;
        drop(qd);
        if (!same) return drop(dev), false;
        q->AddRef();
        c.queue = q, c.dev = dev;
        if (FAILED(c.dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&c.fence)))) return dropChain(c), false;
        c.fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        c.sc = sc;
        vhLog("frame: drawing in the game's own frame (the swap chain's queue found)");
    }
    DXGI_SWAP_CHAIN_DESC1 d{};
    if (FAILED(sc->GetDesc1(&d)) || !d.BufferCount) return false;
    c.buffers = d.BufferCount, c.width = d.Width, c.height = d.Height, c.format = d.Format;
    return true;
}

// ---- plugins: an open command list, the back buffer a render target
bool callGuarded(VhPresentFn fn, const VhPresent* p, void* ctx) {
    __try {
        fn(p, ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void runCallbacks(Chain& c) {
    std::lock_guard<std::recursive_mutex> lock(g_cbLock);
    if (g_callbacks.empty() || c.listBroken) return;
    const UINT i = c.sc->GetCurrentBackBufferIndex();
    if (c.alloc.size() != c.buffers) {
        waitIdle(c);
        for (auto*& a : c.alloc) drop(a);
        c.alloc.assign(c.buffers, nullptr);
        c.allocDone.assign(c.buffers, 0);
        drop(c.rtvHeap);
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, c.buffers, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        bool ok = SUCCEEDED(c.dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&c.rtvHeap)));
        for (UINT b = 0; ok && b < c.buffers; b++)
            ok = SUCCEEDED(c.dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.alloc[b])));
        if (ok && !c.list)
            ok = SUCCEEDED(c.dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c.alloc[0], nullptr,
                                                    IID_PPV_ARGS(&c.list))) &&
                 SUCCEEDED(c.list->Close());
        if (!ok) {
            c.listBroken = true;
            vhLog("frame: could not make a command list for presentRegister: its callbacks are off");
            return;
        }
        c.rtvStep = c.dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }
    if (c.fence->GetCompletedValue() < c.allocDone[i] && SUCCEEDED(c.fence->SetEventOnCompletion(c.allocDone[i], c.fenceEvent)))
        WaitForSingleObject(c.fenceEvent, 2000);
    ID3D12Resource* bb = nullptr;
    if (FAILED(c.sc->GetBuffer(i, IID_PPV_ARGS(&bb)))) return;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = c.rtvHeap->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(i) * c.rtvStep;
    c.dev->CreateRenderTargetView(bb, nullptr, rtv);
    c.alloc[i]->Reset();
    c.list->Reset(c.alloc[i], nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {bb, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PRESENT,
                    D3D12_RESOURCE_STATE_RENDER_TARGET};
    c.list->ResourceBarrier(1, &b);
    c.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(c.width), static_cast<float>(c.height), 0, 1};
    const D3D12_RECT sr{0, 0, static_cast<LONG>(c.width), static_cast<LONG>(c.height)};
    c.list->RSSetViewports(1, &vp);
    c.list->RSSetScissorRects(1, &sr);
    VhPresent info{sizeof(VhPresent), c.sc, c.queue, c.dev, c.list, bb, rtv.ptr, static_cast<int>(c.width),
                   static_cast<int>(c.height), static_cast<uint32_t>(c.format)};
    for (size_t k = 0; k < g_callbacks.size();) {
        if (callGuarded(g_callbacks[k].fn, &info, g_callbacks[k].ctx)) {
            k++;
            continue;
        }
        vhLog("frame: a presentRegister callback (module %p) faulted: it is removed", g_callbacks[k].module);
        pluginFaultLater(g_callbacks[k].module);
        g_callbacks.erase(g_callbacks.begin() + k);
    }
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    c.list->ResourceBarrier(1, &b);
    if (SUCCEEDED(c.list->Close())) {
        ID3D12CommandList* l = c.list;
        c.queue->ExecuteCommandLists(1, &l);
        c.allocDone[i] = c.fenceNext++;
        c.queue->Signal(c.fence, c.allocDone[i]);
    } else {
        c.listBroken = true;
        vhLog("frame: a presentRegister callback left the command list unusable: the callbacks are off");
    }
    bb->Release();
}

// ---- the overlay: its picture drawn over the back buffer with Direct2D on D3D11On12
bool overlayDevices(Chain& c) {
    if (c.dc) return true;
    IUnknown* q = c.queue;
    if (FAILED(D3D11On12CreateDevice(c.dev, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, &q, 1, 0, &c.d11, &c.c11,
                                     nullptr)) ||
        FAILED(c.d11->QueryInterface(IID_PPV_ARGS(&c.on12))))
        return false;
    IDXGIDevice* dx = nullptr;
    const D2D1_FACTORY_OPTIONS fo{D2D1_DEBUG_LEVEL_NONE};
    bool ok = SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo,
                                          reinterpret_cast<void**>(&c.d2f))) &&
              SUCCEEDED(c.d11->QueryInterface(IID_PPV_ARGS(&dx))) && SUCCEEDED(c.d2f->CreateDevice(dx, &c.d2dev)) &&
              SUCCEEDED(c.d2dev->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &c.dc));
    drop(dx);
    return ok;
}

bool overlayTargets(Chain& c) {
    if (c.targets.size() == c.buffers) return true;
    for (UINT i = 0; i < c.buffers; i++) {
        ID3D12Resource* bb = nullptr;
        ID3D11Resource* w = nullptr;
        IDXGISurface* s = nullptr;
        ID2D1Bitmap1* t = nullptr;
        const D3D11_RESOURCE_FLAGS f{D3D11_BIND_RENDER_TARGET, 0, 0, 0};
        const auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                   D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED));
        const bool ok = SUCCEEDED(c.sc->GetBuffer(i, IID_PPV_ARGS(&bb))) &&
                        SUCCEEDED(c.on12->CreateWrappedResource(bb, &f, D3D12_RESOURCE_STATE_PRESENT,
                                                                D3D12_RESOURCE_STATE_PRESENT, IID_PPV_ARGS(&w))) &&
                        SUCCEEDED(w->QueryInterface(IID_PPV_ARGS(&s))) &&
                        SUCCEEDED(c.dc->CreateBitmapFromDxgiSurface(s, &props, &t));
        drop(bb);
        drop(s);
        if (!ok) {
            drop(w);
            drop(t);
            vhLog("frame: Direct2D can't draw on the back buffer (format %d)", static_cast<int>(c.format));
            dropBuffers(c);
            return false;
        }
        c.wrapped.push_back(w);
        c.targets.push_back(t);
    }
    return true;
}

// drawBlur: each rectangle of the back buffer blurred in place (Direct2D's Gaussian blur, standard deviation a third of
// the strength in pixels). copyBlurs copies the parts under them, with the strength's reach around each, into a texture
// of our own with D3D11; Direct2D reads that texture with its alpha ignored, as a game's back buffer alpha is often 0
// (Direct2D's own copy keeps the target's premultiplied alpha, and blurs such a picture to black). drawBlurs then draws
// them blurred, clipped to each rectangle, inside BeginDraw and before the overlay's picture goes over them.
struct BlurPass { D2D1_RECT_F clip; float sigma; };
void logBlurFailure(const char* what, HRESULT hr) {
    static bool told = false;  // once
    if (!told) told = true, vhLog("frame: drawBlur can't %s (0x%08X): no blur", what, static_cast<unsigned>(hr));
}
DXGI_FORMAT plainFormat(DXGI_FORMAT f) {  // the same bits without sRGB: Direct2D blurs them as they are
    return f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ? DXGI_FORMAT_B8G8R8A8_UNORM : f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ? DXGI_FORMAT_R8G8B8A8_UNORM : f;
}
std::vector<BlurPass> copyBlurs(Chain& c, UINT i, const std::vector<OverlayBlur>& blurs) {
    std::vector<BlurPass> passes;
    ID3D11Texture2D* bb = nullptr;
    HRESULT hr = c.wrapped[i]->QueryInterface(IID_PPV_ARGS(&bb));
    if (FAILED(hr)) return logBlurFailure("read the back buffer", hr), passes;
    D3D11_TEXTURE2D_DESC d{};
    bb->GetDesc(&d);
    if (!c.blurCopy) {
        D3D11_TEXTURE2D_DESC td{d.Width, d.Height, 1, 1, plainFormat(d.Format), {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        IDXGISurface* surf = nullptr;
        if (FAILED(hr = c.d11->CreateTexture2D(&td, nullptr, &c.blurTex)) || FAILED(hr = c.blurTex->QueryInterface(IID_PPV_ARGS(&surf))) ||
            FAILED(hr = c.dc->CreateBitmapFromDxgiSurface(
                       surf, D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(td.Format, D2D1_ALPHA_MODE_IGNORE)), &c.blurCopy))) {
            drop(surf), drop(c.blurTex), drop(bb);
            return logBlurFailure("make its copy of the back buffer", hr), passes;
        }
        drop(surf);
    }
    if (!c.blurFx) {
        if (FAILED(hr = c.dc->CreateEffect(CLSID_D2D1GaussianBlur, &c.blurFx))) return drop(bb), logBlurFailure("make the blur effect", hr), passes;
        c.blurFx->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_HARD);
        c.blurFx->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED);
    }
    for (const OverlayBlur& b : blurs) {
        const float px = std::clamp(b.strength * c.height, 0.f, 250.f);
        if (px < 0.5f) continue;
        const float l = b.x * c.width, t = b.y * c.height, r = (b.x + b.w) * c.width, bo = (b.y + b.h) * c.height;
        auto at = [](float v, UINT most) { return static_cast<UINT>(std::clamp(v, 0.f, float(most))); };
        const D3D11_BOX box{at(l - px, d.Width), at(t - px, d.Height), 0, at(r + px, d.Width), at(bo + px, d.Height), 1};
        if (box.right <= box.left || box.bottom <= box.top) continue;
        c.c11->CopySubresourceRegion(c.blurTex, 0, box.left, box.top, 0, bb, 0, &box);
        passes.push_back({D2D1::RectF(l, t, r, bo), px / 3});
    }
    drop(bb);
    return passes;
}
void drawBlurs(Chain& c, const std::vector<BlurPass>& passes) {
    c.blurFx->SetInput(0, c.blurCopy);
    for (const BlurPass& p : passes) {
        c.blurFx->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, p.sigma);
        c.dc->PushAxisAlignedClip(p.clip, D2D1_ANTIALIAS_MODE_ALIASED);
        c.dc->DrawImage(c.blurFx, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_COPY);
        c.dc->PopAxisAlignedClip();
    }
    c.blurFx->SetInput(0, nullptr);
}

void drawOverlay(Chain& c) {
    if (c.overlayBroken) return;
    std::vector<OverlayBlur> blurs;
    overlayBlurRects(&blurs);
    RECT box{};
    int cw = 0, ch = 0;
    bool picture = false;
    {
        std::lock_guard<std::mutex> lock(g_picLock);
        picture = !g_pic.empty() && g_picCW > 0 && g_picCH > 0;
        if (!picture && blurs.empty()) return;
        box = g_picBox, cw = g_picCW, ch = g_picCH;
        const int w = box.right - box.left, h = box.bottom - box.top;
        if (!overlayDevices(c) || !overlayTargets(c)) {
            c.overlayBroken = true;
            vhLog("frame: the overlay can't be drawn in the game's frame here: its window is used");
            return;
        }
        if (picture && (c.picSerial != g_picSerial || !c.pic)) {
            if (c.pic && (c.picW != w || c.picH != h)) drop(c.pic);
            if (!c.pic) {
                const auto props = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
                if (FAILED(c.dc->CreateBitmap(D2D1::SizeU(w, h), g_pic.data(), w * 4, props, &c.pic))) return;
                c.picW = w, c.picH = h;
            } else {
                c.pic->CopyFromMemory(nullptr, g_pic.data(), w * 4);
            }
            c.picSerial = g_picSerial;
        }
    }
    const UINT i = c.sc->GetCurrentBackBufferIndex();
    if (i >= c.targets.size()) return;
    const float sx = static_cast<float>(c.width) / cw, sy = static_cast<float>(c.height) / ch;
    c.on12->AcquireWrappedResources(&c.wrapped[i], 1);
    const std::vector<BlurPass> passes = blurs.empty() ? std::vector<BlurPass>() : copyBlurs(c, i, blurs);
    c.dc->SetTarget(c.targets[i]);
    c.dc->BeginDraw();
    if (!passes.empty()) drawBlurs(c, passes);
    if (picture && c.pic)
        c.dc->DrawBitmap(c.pic, D2D1::RectF(box.left * sx, box.top * sy, box.right * sx, box.bottom * sy), 1.0f,
                         D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    c.dc->EndDraw();
    c.dc->SetTarget(nullptr);
    c.on12->ReleaseWrappedResources(&c.wrapped[i], 1);
    c.c11->Flush();
}

// ---- captureScreen, and frameshot (the console and the control pipe): the frame as it goes out, as a PNG. A request waits
// for the next frame; one that overlay is FALSE for is taken before ViceHook's overlay and the plugins' present
// callbacks draw, so it is the game's picture alone
struct ShotRequest {
    int id;
    std::wstring path;
    bool overlay;
    ULONGLONG asked;
    int state = 0;  // 0 waiting for a frame, 2 taken and being written, 1 saved, -1 failed
};
std::mutex g_shotLock;
std::vector<ShotRequest> g_shots;  // every request, oldest first; finished ones are dropped past 64
int g_shotNext = 1;
constexpr ULONGLONG kShotWaitMs = 10000;  // a request no frame took in this long failed

void shotDone(int id, bool ok) {
    std::lock_guard<std::mutex> lock(g_shotLock);
    for (auto& r : g_shots)
        if (r.id == id) r.state = ok ? 1 : -1;
}
// The oldest waiting request of this kind, if there is one: one a frame, as each waits for the GPU
bool takeShot(bool overlay, ShotRequest* out) {
    std::lock_guard<std::mutex> lock(g_shotLock);
    for (auto& r : g_shots)
        if (r.state == 0 && r.overlay == overlay) return r.state = 2, *out = r, true;
    return false;
}

void writePng(std::vector<uint32_t> px, UINT w, UINT h, std::wstring path, int id) {  // on a thread of its own: COM, and the present goes on
    const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* wic = nullptr;
    IWICBitmap* bmp = nullptr;
    IWICStream* st = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* fr = nullptr;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    const bool ok =
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) &&
        SUCCEEDED(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGRA, w * 4, w * h * 4,
                                              reinterpret_cast<BYTE*>(px.data()), &bmp)) &&
        SUCCEEDED(wic->CreateStream(&st)) && SUCCEEDED(st->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
        SUCCEEDED(enc->Initialize(st, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&fr, nullptr)) &&
        SUCCEEDED(fr->Initialize(nullptr)) && SUCCEEDED(fr->SetSize(w, h)) && SUCCEEDED(fr->SetPixelFormat(&fmt)) &&
        SUCCEEDED(fr->WriteSource(bmp, nullptr)) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
    drop(fr), drop(enc), drop(st), drop(bmp), drop(wic);
    if (SUCCEEDED(co)) CoUninitialize();
    shotDone(id, ok);
    vhLog(ok ? "frame: saved %ls, %ux%u" : "frame: %ls not saved (%ux%u)", path.c_str(), w, h);
}

// Copies back buffer I as it is now and writes it as the request says, opaque, 8 bits a channel
void saveFrame(Chain& c, UINT i, const ShotRequest& r) {
    const auto fail = [&](const char* why) {
        shotDone(r.id, false);
        vhLog("frame: %ls not saved: %s", r.path.c_str(), why);
    };
    const DXGI_FORMAT f = c.format;
    const bool bgra = f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const bool rgba = f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    const bool ten = f == DXGI_FORMAT_R10G10B10A2_UNORM;
    if (!bgra && !rgba && !ten) return fail(("back buffer format " + std::to_string(static_cast<int>(f))).c_str());
    if (!c.shotList &&
        (FAILED(c.dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&c.shotAlloc))) ||
         FAILED(c.dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, c.shotAlloc, nullptr, IID_PPV_ARGS(&c.shotList))) ||
         FAILED(c.shotList->Close()))) {
        drop(c.shotList);
        return fail("no command list");
    }
    ID3D12Resource* bb = nullptr;
    if (FAILED(c.sc->GetBuffer(i, IID_PPV_ARGS(&bb)))) return fail("no back buffer");
    const D3D12_RESOURCE_DESC d = bb->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 total = 0;
    c.dev->GetCopyableFootprints(&d, 0, 1, 0, &fp, nullptr, nullptr, &total);
    const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, total, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                 D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    ID3D12Resource* rb = nullptr;
    if (FAILED(c.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&rb)))) {
        drop(bb);
        return fail("no memory to read the frame back");
    }
    waitIdle(c);  // the allocator's last list is done
    c.shotAlloc->Reset();
    c.shotList->Reset(c.shotAlloc, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition = {bb, 0, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
    c.shotList->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{rb, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION src{bb, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    src.SubresourceIndex = 0;
    c.shotList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    c.shotList->ResourceBarrier(1, &b);
    c.shotList->Close();
    ID3D12CommandList* l = c.shotList;
    c.queue->ExecuteCommandLists(1, &l);
    waitIdle(c);
    const UINT w = static_cast<UINT>(d.Width), h = d.Height;
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    uint8_t* m = nullptr;
    if (SUCCEEDED(rb->Map(0, nullptr, reinterpret_cast<void**>(&m)))) {
        for (UINT y = 0; y < h; y++) {
            const auto* row = reinterpret_cast<const uint32_t*>(m + fp.Offset + static_cast<size_t>(y) * fp.Footprint.RowPitch);
            for (UINT x = 0; x < w; x++) {
                const uint32_t v = row[x];
                uint32_t o = v;
                if (rgba) o = (v & 0xFF00FF00) | ((v >> 16) & 0xFF) | ((v & 0xFF) << 16);
                if (ten) o = (((v >> 2) & 0xFF) << 16) | (((v >> 12) & 0xFF) << 8) | ((v >> 22) & 0xFF);
                px[static_cast<size_t>(y) * w + x] = o | 0xFF000000;
            }
        }
        rb->Unmap(0, nullptr);
        std::thread(writePng, std::move(px), w, h, r.path, r.id).detach();
    } else {
        fail("the frame could not be read back");
    }
    drop(rb);
    drop(bb);
}

// ---- the hooks
typedef HRESULT(STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* Present1Fn)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
typedef HRESULT(STDMETHODCALLTYPE* ResizeFn)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* Resize1Fn)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*,
                                              IUnknown* const*);
typedef void(STDMETHODCALLTYPE* ExecuteFn)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
PresentFn g_present;
ExecuteFn g_execute;
Present1Fn g_present1;
ResizeFn g_resize;
Resize1Fn g_resize1;
thread_local int t_inPresent;  // Present1 may call Present inside dxgi: the frame is drawn on once

void phoneScreenAge();  // the phone's screen (below)
void beforePresent(IDXGISwapChain* sc, UINT flags) {
    if (t_inPresent++ || (flags & DXGI_PRESENT_TEST)) return;
    g_lastPresent = GetTickCount64();
    IDXGISwapChain3* sc3 = nullptr;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) return;
    {
        std::lock_guard<std::mutex> lock(g_chainLock);
        if (attach(g_chain, sc3)) {
            const UINT i = sc3->GetCurrentBackBufferIndex();
            ShotRequest shot;
            if (takeShot(false, &shot)) saveFrame(g_chain, i, shot);  // the game's frame alone
            runCallbacks(g_chain);
            if (g_inFrame) drawOverlay(g_chain);
            if (takeShot(true, &shot)) saveFrame(g_chain, i, shot);
            phoneScreenAge();
        }
    }
    sc3->Release();
}

// ---- The phone's screen (phoneScreenShow). The phone's screen is a 512 x 1024 render target that the game's UI draws into
// each frame and the phone model samples later in the same frame, so a picture drawn at Present is too late. The game moves
// it with enhanced barriers (ID3D12GraphicsCommandList7::Barrier): once a frame, in one list, from the render target layout
// to generic read when the UI's pass ends, and a few ms later in another list back. The device's CreateRenderTargetView
// finds the target (the one 512 x 1024 RGBA8 target); the list that takes it out of the render target layout is remembered,
// and when it is submitted (ExecuteCommandLists) a list of ours is submitted right after it: a full-screen triangle that
// blends the plugin's picture over the phone's screen, between two barriers of the same kind. The game's own lists are never
// touched. The picture is a recorded layer that overlay.cpp paints (phonePictureSet). Found on build 1.0.2.1 under larp
// (docs/research/phone-screen.md).
typedef void(STDMETHODCALLTYPE* CreateRtvFn)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
typedef void(STDMETHODCALLTYPE* Barrier7Fn)(ID3D12GraphicsCommandList7*, UINT32, const D3D12_BARRIER_GROUP*);
typedef HRESULT(WINAPI* D3DCompileFn)(LPCVOID, SIZE_T, LPCSTR, const void*, void*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
CreateRtvFn g_createRtv;
Barrier7Fn g_barrier7;
std::atomic<ID3D12Resource*> g_phoneRt{nullptr};   // the phone's target (held: a reference of ours)
std::atomic<bool> g_phoneTrack{false};             // phoneScreenShow or phoneScreenOpen was called: the hooks look
std::atomic<bool> g_phoneHasPic{false};            // a picture is to be drawn
std::atomic<ULONGLONG> g_phoneLastEnd{0};          // when the UI's pass was last seen to end
std::atomic<uint32_t> g_phoneSync{0x1200}, g_phoneAccess{0x880}, g_phoneLayout{1};  // what the game's barrier leaves the target in
std::atomic<int> g_phoneInjected{0};
std::mutex g_phoneMx;
struct PhoneMark { ID3D12CommandList* l; unsigned frame; };
PhoneMark g_phoneEnd[64];  // the lists that took the target out of the render target layout and are not submitted yet
int g_phoneEndN = 0;
std::atomic<unsigned> g_phoneFrame{0};
std::mutex g_phonePicMx;
std::vector<uint32_t> g_phonePicPx;  // the picture, 512 x 1024 premultiplied BGRA (empty: none)
unsigned g_phonePicSerial = 0;

void phoneScreenAge() {  // each Present: a list the engine recorded and never submitted is not kept for ever
    if (!g_phoneTrack.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_phoneMx);
    const unsigned now = ++g_phoneFrame;
    for (int k = 0; k < g_phoneEndN;)
        if (now - g_phoneEnd[k].frame > 8) g_phoneEnd[k] = g_phoneEnd[--g_phoneEndN];
        else k++;
}
void markPhoneEnd(ID3D12CommandList* l) {
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int k = 0; k < g_phoneEndN; k++)
        if (g_phoneEnd[k].l == l) return void(g_phoneEnd[k].frame = g_phoneFrame.load());
    if (g_phoneEndN < 64) g_phoneEnd[g_phoneEndN++] = {l, g_phoneFrame.load()};
}
void STDMETHODCALLTYPE hkCreateRtv(ID3D12Device* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* v, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    if (g_phoneTrack.load(std::memory_order_relaxed) && r && r != g_phoneRt.load(std::memory_order_relaxed)) {
        const D3D12_RESOURCE_DESC rd = r->GetDesc();
        if (rd.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && rd.Width == 512 && rd.Height == 1024 &&
            (rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM || rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || rd.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS)) {
            r->AddRef();  // held, so the address is not another resource's while it is the phone's
            if (ID3D12Resource* old = g_phoneRt.exchange(r)) old->Release();
            vhLog("phone screen: the phone's target is resource %p (format %d)", r, rd.Format);
        }
    }
    g_createRtv(d, r, v, h);
}
void STDMETHODCALLTYPE hkBarrier7(ID3D12GraphicsCommandList7* l, UINT32 n, const D3D12_BARRIER_GROUP* g) {
    ID3D12Resource* rt = g_phoneRt.load(std::memory_order_relaxed);
    if (rt && g_phoneTrack.load(std::memory_order_relaxed))
        for (UINT32 i = 0; i < n; i++)
            if (g[i].Type == D3D12_BARRIER_TYPE_TEXTURE)
                for (UINT32 j = 0; j < g[i].NumBarriers; j++) {
                    const D3D12_TEXTURE_BARRIER& t = g[i].pTextureBarriers[j];
                    if (t.pResource != rt || t.LayoutBefore != D3D12_BARRIER_LAYOUT_RENDER_TARGET || t.LayoutAfter == D3D12_BARRIER_LAYOUT_RENDER_TARGET) continue;
                    g_phoneLastEnd = GetTickCount64();  // the UI's pass ends: the phone is on screen
                    if (g_phoneHasPic.load(std::memory_order_relaxed)) {
                        markPhoneEnd(l);
                        g_phoneSync = t.SyncAfter, g_phoneAccess = t.AccessAfter, g_phoneLayout = t.LayoutAfter;
                    }
                }
    g_barrier7(l, n, g);
}

const char kPhoneShader[] =
    "Texture2D<float4> pic : register(t0);\n"
    "struct VOut { float4 pos : SV_Position; };\n"
    "VOut VS(uint id : SV_VertexID) {\n"
    "  VOut o;\n"
    "  float2 p = float2((id << 1) & 2, id & 2);\n"
    "  o.pos = float4(p * float2(2, -2) + float2(-1, 1), 0, 1);\n"
    "  return o;\n"
    "}\n"
    "float3 dec(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }\n"
    "float4 PS(VOut i) : SV_Target {\n"
    "  float4 s = pic.Load(int3(int2(i.pos.xy), 0));\n"
    "  if (s.a <= 0) return 0;\n"
    "#ifdef SRGB\n"
    "  return float4(dec(s.rgb / s.a) * s.a, s.a);\n"
    "#else\n"
    "  return s;\n"
    "#endif\n"
    "}\n";
struct PhonePipe {
    ID3D12RootSignature* root = nullptr;
    ID3D12PipelineState* pso = nullptr;
    DXGI_FORMAT psoFormat = DXGI_FORMAT_UNKNOWN;
    ID3D12DescriptorHeap* srvHeap = nullptr;
    ID3D12DescriptorHeap* rtvHeap = nullptr;
    ID3D12Resource* rtvFor = nullptr;
    ID3D12Resource* tex = nullptr;
    ID3D12Resource* upload[4] = {};
    unsigned uploadNext = 0;
    bool haveTex = false;  // tex holds a picture to draw
    unsigned serial = 0;   // the picture (phonePictureSet) that tex holds
    ID3D12CommandAllocator* alloc[8] = {};
    unsigned allocNext = 0;
    ID3D12GraphicsCommandList* list = nullptr;
    bool failed = false;
    int said = 0;
} g_pp;
bool phonePipeSay(const char* what, HRESULT hr) {
    if (g_pp.said++ < 8) vhLog("phone screen: %s (0x%08lx)", what, static_cast<unsigned long>(hr));
    return false;
}
// The pipeline for the format of the target (an sRGB target gets the shader's decode: its hardware encodes on write)
bool phonePipeFor(ID3D12Device* d, DXGI_FORMAT fmt) {
    if (g_pp.pso && g_pp.psoFormat == fmt) return true;
    if (g_pp.failed) return false;
    static HMODULE comp = LoadLibraryW(L"d3dcompiler_47.dll");
    const auto compile = comp ? reinterpret_cast<D3DCompileFn>(GetProcAddress(comp, "D3DCompile")) : nullptr;
    if (!compile) return g_pp.failed = true, phonePipeSay("no d3dcompiler_47.dll", 0);
    const bool srgb = fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const D3D_SHADER_MACRO macros[] = {{"SRGB", "1"}, {nullptr, nullptr}};
    ID3DBlob *vs = nullptr, *ps = nullptr, *err = nullptr;
    HRESULT hr = compile(kPhoneShader, sizeof(kPhoneShader) - 1, "phone", nullptr, nullptr, "VS", "vs_5_0", 0, 0, &vs, &err);
    if (SUCCEEDED(hr)) hr = compile(kPhoneShader, sizeof(kPhoneShader) - 1, "phone", srgb ? macros : nullptr, nullptr, "PS", "ps_5_0", 0, 0, &ps, &err);
    if (FAILED(hr)) {
        if (err) vhLog("phone screen: shader: %s", static_cast<const char*>(err->GetBufferPointer()));
        drop(vs), drop(ps), drop(err);
        return g_pp.failed = true, phonePipeSay("the shader did not compile", hr);
    }
    drop(err);
    if (!g_pp.root) {
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable = {1, &range};
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rd{1, &param, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ID3DBlob *sig = nullptr, *serr = nullptr;
        hr = D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &serr);
        if (SUCCEEDED(hr)) hr = d->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&g_pp.root));
        drop(sig), drop(serr);
        if (FAILED(hr)) return drop(vs), drop(ps), g_pp.failed = true, phonePipeSay("the root signature", hr);
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = g_pp.root;
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    for (auto& r : pd.BlendState.RenderTarget) {  // every field a valid value, as the usual defaults have them
        r.BlendEnable = FALSE, r.LogicOpEnable = FALSE;
        r.SrcBlend = D3D12_BLEND_ONE, r.DestBlend = D3D12_BLEND_ZERO, r.BlendOp = D3D12_BLEND_OP_ADD;
        r.SrcBlendAlpha = D3D12_BLEND_ONE, r.DestBlendAlpha = D3D12_BLEND_ZERO, r.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        r.LogicOp = D3D12_LOGIC_OP_NOOP, r.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    pd.DepthStencilState.DepthEnable = FALSE, pd.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    pd.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS, pd.DepthStencilState.StencilEnable = FALSE;
    pd.DepthStencilState.StencilReadMask = pd.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_READ_MASK;
    pd.DepthStencilState.FrontFace = pd.DepthStencilState.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
    auto& rtb = pd.BlendState.RenderTarget[0];  // the picture is premultiplied: ONE and INV_SRC_ALPHA
    rtb.BlendEnable = TRUE, rtb.SrcBlend = D3D12_BLEND_ONE, rtb.DestBlend = D3D12_BLEND_INV_SRC_ALPHA, rtb.BlendOp = D3D12_BLEND_OP_ADD;
    rtb.SrcBlendAlpha = D3D12_BLEND_ONE, rtb.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA, rtb.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState = {D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_NONE, FALSE, 0, 0.f, 0.f, TRUE, FALSE, FALSE, 0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF};
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = fmt;
    pd.SampleDesc.Count = 1;
    drop(g_pp.pso);
    hr = d->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&g_pp.pso));
    drop(vs), drop(ps);
    if (FAILED(hr)) return g_pp.failed = true, phonePipeSay("CreateGraphicsPipelineState", hr);
    g_pp.psoFormat = fmt;
    return true;
}
// Our list for the phone's screen: the picture, if it is new, goes up; then it is drawn over the target between two barriers
// of the same kind as the game's (from the layout the game left the target in to the render target, and back)
bool injectPhone(ID3D12CommandQueue* q, ID3D12Resource* rt) {
    ID3D12Device* d = nullptr;
    if (FAILED(q->GetDevice(IID_PPV_ARGS(&d)))) return false;
    struct Release { ID3D12Device* d; ~Release() { d->Release(); } } rel{d};
    const D3D12_RESOURCE_DESC rd = rt->GetDesc();
    DXGI_FORMAT fmt = rd.Format;
    if (fmt == DXGI_FORMAT_R8G8B8A8_TYPELESS) fmt = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    if (!phonePipeFor(d, fmt)) return false;
    bool upload = false;
    std::vector<uint32_t> px;
    {
        std::lock_guard<std::mutex> lock(g_phonePicMx);
        if (g_phonePicSerial != g_pp.serial) {
            g_pp.serial = g_phonePicSerial;
            if (g_phonePicPx.empty()) g_pp.haveTex = false;
            else px = g_phonePicPx, upload = true;
        }
    }
    if (!upload && !g_pp.haveTex) return true;  // nothing to draw: the game's own screen stays
    if (!g_pp.srvHeap) {
        const D3D12_DESCRIPTOR_HEAP_DESC sh{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        const D3D12_DESCRIPTOR_HEAP_DESC rh{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
        if (FAILED(d->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&g_pp.srvHeap))) || FAILED(d->CreateDescriptorHeap(&rh, IID_PPV_ARGS(&g_pp.rtvHeap))))
            return g_pp.failed = true, phonePipeSay("descriptor heaps", 0);
    }
    if (!g_pp.tex) {
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC td{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 512, 1024, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
        const HRESULT hr = d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g_pp.tex));
        if (FAILED(hr)) return g_pp.failed = true, phonePipeSay("the picture's texture", hr);
        d->CreateShaderResourceView(g_pp.tex, nullptr, g_pp.srvHeap->GetCPUDescriptorHandleForHeapStart());
    }
    if (g_pp.rtvFor != rt) d->CreateRenderTargetView(rt, nullptr, g_pp.rtvHeap->GetCPUDescriptorHandleForHeapStart()), g_pp.rtvFor = rt;
    ID3D12CommandAllocator*& a = g_pp.alloc[g_pp.allocNext++ % 8];
    if (!a && FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return false;
    if (!g_pp.list) {
        if (FAILED(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&g_pp.list)))) return false;
        g_pp.list->Close();
    }
    ID3D12GraphicsCommandList7* l7 = nullptr;
    if (FAILED(g_pp.list->QueryInterface(IID_PPV_ARGS(&l7)))) return g_pp.failed = true, phonePipeSay("no ID3D12GraphicsCommandList7", 0);
    a->Reset();
    g_pp.list->Reset(a, nullptr);
    if (upload) {  // the picture goes up when it is new
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
        UINT rows = 0;
        UINT64 rowSize = 0, total = 0;
        const D3D12_RESOURCE_DESC td = g_pp.tex->GetDesc();
        d->GetCopyableFootprints(&td, 0, 1, 0, &fp, &rows, &rowSize, &total);
        ID3D12Resource*& up = g_pp.upload[g_pp.uploadNext++ % 4];
        drop(up);
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
        const D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, total, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        uint8_t* map = nullptr;
        if (FAILED(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&up))) ||
            FAILED(up->Map(0, nullptr, reinterpret_cast<void**>(&map)))) {
            g_pp.list->Close(), drop(l7);
            return g_pp.failed = true, phonePipeSay("the upload buffer", 0);
        }
        for (UINT y = 0; y < rows; y++) memcpy(map + fp.Offset + y * fp.Footprint.RowPitch, &px[y * 512], 512 * 4);
        up->Unmap(0, nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {g_pp.tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST};
        g_pp.list->ResourceBarrier(1, &b);
        D3D12_TEXTURE_COPY_LOCATION dst{g_pp.tex, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX}, src{up, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.SubresourceIndex = 0;
        src.PlacedFootprint = fp;
        g_pp.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        g_pp.list->ResourceBarrier(1, &b);
        g_pp.haveTex = true;
    }
    D3D12_TEXTURE_BARRIER tb{};
    tb.SyncBefore = static_cast<D3D12_BARRIER_SYNC>(g_phoneSync.load()), tb.SyncAfter = D3D12_BARRIER_SYNC_RENDER_TARGET;
    tb.AccessBefore = static_cast<D3D12_BARRIER_ACCESS>(g_phoneAccess.load()), tb.AccessAfter = D3D12_BARRIER_ACCESS_RENDER_TARGET;
    tb.LayoutBefore = static_cast<D3D12_BARRIER_LAYOUT>(g_phoneLayout.load()), tb.LayoutAfter = D3D12_BARRIER_LAYOUT_RENDER_TARGET;
    tb.pResource = rt;
    tb.Subresources.IndexOrFirstMipLevel = 0xFFFFFFFF;  // every subresource
    D3D12_BARRIER_GROUP bg{};
    bg.Type = D3D12_BARRIER_TYPE_TEXTURE, bg.NumBarriers = 1, bg.pTextureBarriers = &tb;
    l7->Barrier(1, &bg);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_pp.rtvHeap->GetCPUDescriptorHandleForHeapStart();
    ID3D12DescriptorHeap* heaps[] = {g_pp.srvHeap};
    const D3D12_VIEWPORT vp{0, 0, static_cast<float>(rd.Width), static_cast<float>(rd.Height), 0, 1};
    const D3D12_RECT sc{0, 0, static_cast<LONG>(rd.Width), static_cast<LONG>(rd.Height)};
    g_pp.list->SetGraphicsRootSignature(g_pp.root);
    g_pp.list->SetPipelineState(g_pp.pso);
    g_pp.list->SetDescriptorHeaps(1, heaps);
    g_pp.list->SetGraphicsRootDescriptorTable(0, g_pp.srvHeap->GetGPUDescriptorHandleForHeapStart());
    g_pp.list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    g_pp.list->RSSetViewports(1, &vp);
    g_pp.list->RSSetScissorRects(1, &sc);
    g_pp.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_pp.list->DrawInstanced(3, 1, 0, 0);
    std::swap(tb.SyncBefore, tb.SyncAfter), std::swap(tb.AccessBefore, tb.AccessAfter), std::swap(tb.LayoutBefore, tb.LayoutAfter);
    l7->Barrier(1, &bg);
    drop(l7);
    g_pp.list->Close();
    ID3D12CommandList* cl = g_pp.list;
    g_execute(q, 1, &cl);
    g_phoneInjected++;
    return true;
}

void STDMETHODCALLTYPE hkExecute(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {
    if (q->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) t_lastQueue = q, g_lastQueue = q;
    if (n && g_phoneHasPic.load(std::memory_order_relaxed) && g_phoneTrack.load(std::memory_order_relaxed)) {
        ID3D12Resource* rt = g_phoneRt.load();
        int at = -1;
        {
            std::lock_guard<std::mutex> lock(g_phoneMx);
            for (UINT i = 0; i < n && rt; i++)
                for (int k = 0; k < g_phoneEndN; k++)
                    if (g_phoneEnd[k].l == lists[i]) at = static_cast<int>(i), g_phoneEnd[k] = g_phoneEnd[--g_phoneEndN], k = -1;
        }
        if (at >= 0) {  // the lists up to and including the one that ended the phone's UI pass, then ours, then the rest
            g_execute(q, at + 1, lists);
            injectPhone(q, rt);
            if (static_cast<UINT>(at + 1) < n) g_execute(q, n - at - 1, lists + at + 1);
            return;
        }
    }
    g_execute(q, n, lists);
}

HRESULT STDMETHODCALLTYPE hkPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    beforePresent(sc, flags);
    const HRESULT r = g_present(sc, sync, flags);
    t_inPresent--;
    return r;
}
HRESULT STDMETHODCALLTYPE hkPresent1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) {
    beforePresent(sc, flags);
    const HRESULT r = g_present1(sc, sync, flags, p);
    t_inPresent--;
    return r;
}
void beforeResize(IDXGISwapChain* sc) {
    std::lock_guard<std::mutex> lock(g_chainLock);
    IDXGISwapChain3* sc3 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) {
        if (sc3 == g_chain.sc) dropBuffers(g_chain);
        sc3->Release();
    }
}
HRESULT STDMETHODCALLTYPE hkResize(IDXGISwapChain* sc, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl) {
    beforeResize(sc);
    return g_resize(sc, n, w, h, f, fl);
}
HRESULT STDMETHODCALLTYPE hkResize1(IDXGISwapChain3* sc, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl,
                                    const UINT* mask, IUnknown* const* queues) {
    beforeResize(sc);
    return g_resize1(sc, n, w, h, f, fl, mask, queues);
}

std::atomic<bool> g_hooked{false};
std::mutex g_hookLock;
ULONGLONG g_hookTried;
int g_hookFails;

// A hook made by an earlier try that failed later on is enabled again (its trampoline is kept)
bool hookAt(void* target, void* detour, void** orig) {
    const MH_STATUS made = MH_CreateHook(target, detour, orig);
    if (made != MH_OK && made != MH_ERROR_ALREADY_CREATED) return false;
    const MH_STATUS on = MH_EnableHook(target);
    return on == MH_OK || on == MH_ERROR_ENABLED;
}

// The queue's ExecuteCommandLists (d3d12's code, the same for every queue), from a WARP device of our own
bool hookExecute() {
    IDXGIFactory4* f = nullptr;
    IDXGIAdapter* warp = nullptr;
    ID3D12Device* d = nullptr;
    ID3D12CommandQueue* q = nullptr;
    const D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    bool ok = SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
              SUCCEEDED(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d))) &&
              SUCCEEDED(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    if (ok) ok = hookAt((*reinterpret_cast<void***>(q))[10], reinterpret_cast<void*>(&hkExecute),
                        reinterpret_cast<void**>(&g_execute));
    drop(q);
    drop(d);
    drop(warp);
    drop(f);
    return ok;
}

// The device's CreateRenderTargetView (slot 20) and the enhanced Barrier of a command list (ID3D12GraphicsCommandList7, its last
// slot, 80), from a WARP device and list of our own (d3d12.dll's code, the same for every device and list); once, when the
// phone's screen is first asked for
bool hookPhoneScreen() {
    static bool done = false;
    if (done) return true;
    IDXGIFactory4* f = nullptr;
    IDXGIAdapter* warp = nullptr;
    ID3D12Device* d = nullptr;
    ID3D12CommandAllocator* a = nullptr;
    ID3D12GraphicsCommandList* l = nullptr;
    ID3D12GraphicsCommandList7* l7 = nullptr;
    bool ok = SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
              SUCCEEDED(D3D12CreateDevice(warp, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d))) &&
              SUCCEEDED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a))) &&
              SUCCEEDED(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&l))) &&
              SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&l7)));
    if (!ok) vhLog("phone screen: no ID3D12GraphicsCommandList7 here: the phone's screen can't be drawn on");
    if (ok)
        ok = hookAt((*reinterpret_cast<void***>(d))[20], reinterpret_cast<void*>(&hkCreateRtv), reinterpret_cast<void**>(&g_createRtv)) &&
             hookAt((*reinterpret_cast<void***>(l7))[80], reinterpret_cast<void*>(&hkBarrier7), reinterpret_cast<void**>(&g_barrier7));
    if (!ok) vhLog("phone screen: the render target view or the enhanced barrier could not be hooked");
    drop(l7);
    drop(l);
    drop(a);
    drop(d);
    drop(warp);
    drop(f);
    return done = ok;
}

// dxgi.dll's swap chain functions, from a WARP swap chain on a hidden window of our own
void installHooks() {
    HWND w = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, nullptr, nullptr, nullptr, nullptr);
    IDXGIFactory2* f = nullptr;
    ID3D11Device* d = nullptr;
    IDXGISwapChain1* sc = nullptr;
    void** vt = nullptr;
    if (w && SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d,
                                         nullptr, nullptr)) &&
        SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) {
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = 8, sd.Height = 8, sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM, sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (SUCCEEDED(f->CreateSwapChainForHwnd(d, w, &sd, nullptr, nullptr, &sc))) vt = *reinterpret_cast<void***>(sc);
    }
    IDXGISwapChain3* sc3 = nullptr;
    bool ok = vt && SUCCEEDED(sc->QueryInterface(IID_PPV_ARGS(&sc3)));
    if (ok) {
        void** vt3 = *reinterpret_cast<void***>(sc3);
        ok = hookAt(vt[13], reinterpret_cast<void*>(&hkResize), reinterpret_cast<void**>(&g_resize)) &&
             hookAt(vt3[39], reinterpret_cast<void*>(&hkResize1), reinterpret_cast<void**>(&g_resize1)) &&
             hookAt(vt[8], reinterpret_cast<void*>(&hkPresent), reinterpret_cast<void**>(&g_present)) &&
             hookAt(vt[22], reinterpret_cast<void*>(&hkPresent1), reinterpret_cast<void**>(&g_present1));
    }
    if (sc3) sc3->Release();
    if (sc) sc->Release();
    if (d) d->Release();
    if (f) f->Release();
    if (w) DestroyWindow(w);
    ok = ok && hookExecute();
    g_hooked = ok;
    if (ok) vhLog("frame: the swap chain's Present is hooked");
    else if (g_hookFails++ < 3) vhLog("frame: could not hook the swap chain's Present (tried again in 5 s)");
}

// Hooks once MinHook runs: not from ViceHook's start, which reads the setting before it (a try that fails is made
// again 5 s later)
bool ensureHooks() {
    if (g_hooked) return true;
    std::lock_guard<std::mutex> lock(g_hookLock);
    if (g_hooked) return true;
    const ULONGLONG now = GetTickCount64();
    if (g_hookTried && now - g_hookTried < 5000) return false;
    g_hookTried = now;
    installHooks();
    return g_hooked;
}

}  // namespace

// ---- WinMac's Metal mode
// WinMac (a layer for Macs) draws the game with Metal when WINMAC_GPU=metal, so there is no D3D12 swap chain to draw on.
// Its fork WinMac-flash exports four C functions on the game's executable for an outside overlay: register a call made
// on the presenting thread just before each Metal present, make and free an RGBA texture, and hand it triangles. The
// overlay's picture goes up as one texture, again only when it changes, under one rectangle. Upstream WinMac has none
// of the four: then the overlay stays in its window, and the log says so.
namespace {
struct WmVert {  // 20 bytes: position in the viewport's pixels, texture position, colour (ABGR)
    float x, y, u, v;
    uint32_t rgba;
};
struct WmCmd {  // 40 bytes: clip rectangle (left, top, right, bottom), texture, then which indices
    float x1, y1, x2, y2;
    uint64_t texture;
    uint32_t elems, idxOffset;
    int32_t vtxOffset;
    uint32_t pad;
};
static_assert(sizeof(WmVert) == 20 && sizeof(WmCmd) == 40, "WinMac's layout");
typedef void (*WmTickFn)(void* user, void* hwnd, uint32_t w, uint32_t h);
typedef int (*WmRegisterFn)(WmTickFn, void*);
typedef uint64_t (*WmCreateFn)(uint32_t, uint32_t, const uint8_t*);
typedef void (*WmDestroyFn)(uint64_t);
typedef void (*WmSubmitFn)(float, float, const WmVert*, uint32_t, const uint16_t*, uint32_t, const WmCmd*, uint32_t);
WmCreateFn g_wmCreate;
WmDestroyFn g_wmDestroy;
WmSubmitFn g_wmSubmit;
std::atomic<bool> g_wmOn{false};
std::atomic<ULONGLONG> g_wmTick{0};
// the presenting thread's: what was handed to WinMac last
uint64_t g_wmSerial = ~0ull, g_wmTex;
uint32_t g_wmW, g_wmH;
std::vector<uint8_t> g_wmRgba;

void wmTick(void*, void*, uint32_t w, uint32_t h) {
    g_wmTick = GetTickCount64();
    if (!w || !h) return;
    RECT box{};
    int bw = 0, bh = 0, cw = 0, ch = 0;
    bool fresh = false;
    {
        std::lock_guard<std::mutex> lock(g_picLock);
        if (g_picSerial == g_wmSerial && w == g_wmW && h == g_wmH) return;
        fresh = g_picSerial != g_wmSerial;
        g_wmSerial = g_picSerial;
        if (!g_pic.empty() && g_picCW > 0 && g_picCH > 0) {
            box = g_picBox, cw = g_picCW, ch = g_picCH;
            bw = box.right - box.left, bh = box.bottom - box.top;
            if (fresh && static_cast<size_t>(bw) * bh == g_pic.size()) {
                g_wmRgba.resize(g_pic.size() * 4);
                uint8_t* o = g_wmRgba.data();
                for (uint32_t p : g_pic) {  // premultiplied BGRA to straight RGBA, as WinMac takes it
                    const uint32_t al = p >> 24;
                    auto un = [al](uint32_t c) { return static_cast<uint8_t>(al ? (std::min)(255u, c * 255 / al) : 0); };
                    *o++ = un((p >> 16) & 255), *o++ = un((p >> 8) & 255), *o++ = un(p & 255), *o++ = static_cast<uint8_t>(al);
                }
            } else if (static_cast<size_t>(bw) * bh != g_pic.size()) {
                bw = bh = 0;
            }
        }
    }
    g_wmW = w, g_wmH = h;
    const uint64_t old = g_wmTex;
    if (fresh) g_wmTex = bw > 0 && bh > 0 ? g_wmCreate(bw, bh, g_wmRgba.data()) : 0;
    if (!g_wmTex || bw <= 0 || bh <= 0) {
        g_wmSubmit(static_cast<float>(w), static_cast<float>(h), nullptr, 0, nullptr, 0, nullptr, 0);  // nothing over it
    } else {
        const float sx = static_cast<float>(w) / cw, sy = static_cast<float>(h) / ch;
        const float x0 = box.left * sx, y0 = box.top * sy, x1 = box.right * sx, y1 = box.bottom * sy;
        const WmVert v[4] = {{x0, y0, 0, 0, 0xFFFFFFFF}, {x1, y0, 1, 0, 0xFFFFFFFF}, {x1, y1, 1, 1, 0xFFFFFFFF},
                             {x0, y1, 0, 1, 0xFFFFFFFF}};
        const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        const WmCmd cmd{0, 0, static_cast<float>(w), static_cast<float>(h), g_wmTex, 6, 0, 0, 0};
        g_wmSubmit(static_cast<float>(w), static_cast<float>(h), v, 4, idx, 6, &cmd, 1);
    }
    if (fresh && old && old != g_wmTex) g_wmDestroy(old);  // after the new list is in, so no frame draws a freed texture
}
}  // namespace

void winmacStart() {
    HMODULE exe = GetModuleHandleW(nullptr);
    auto reg = reinterpret_cast<WmRegisterFn>(GetProcAddress(exe, "winmac_overlay_register"));
    auto create = reinterpret_cast<WmCreateFn>(GetProcAddress(exe, "winmac_overlay_create_texture"));
    auto destroy = reinterpret_cast<WmDestroyFn>(GetProcAddress(exe, "winmac_overlay_destroy_texture"));
    auto submit = reinterpret_cast<WmSubmitFn>(GetProcAddress(exe, "winmac_overlay_submit"));
    char gpu[32] = {};
    const bool gpuSet = GetEnvironmentVariableA("WINMAC_GPU", gpu, sizeof(gpu)) > 0;
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(exe, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
    if (!reg && !gpuSet && _wcsicmp(name, L"winmac.exe") != 0) return;  // not WinMac
    char host[64] = "not under Wine";
    typedef void (*HostFn)(const char**, const char**);
    if (auto hv = reinterpret_cast<HostFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_host_version"))) {
        const char *sys = nullptr, *rel = nullptr;
        hv(&sys, &rel);
        snprintf(host, sizeof(host), "Wine on %s %s", sys ? sys : "?", rel ? rel : "");
    }
    const char* mode = gpuSet ? gpu : "unset (WinMac's default is metal)";
    if (reg && create && destroy && submit) {
        g_wmCreate = create, g_wmDestroy = destroy, g_wmSubmit = submit;
        if (reg(wmTick, nullptr) == 1) {
            g_wmOn = true;
            vhLog("WinMac (%s, WINMAC_GPU %s): Metal mode, so the overlay is drawn through WinMac's winmac_overlay_* "
                  "calls before each present, not in a window", host, mode);
        } else {
            vhLog("WinMac (%s, WINMAC_GPU %s): winmac_overlay_* are there but WinMac isn't drawing with Metal: the "
                  "overlay uses its window (or the game's frame with in_frame=1)", host, mode);
        }
    } else {
        vhLog("WinMac (%s, WINMAC_GPU %s): this WinMac has no winmac_overlay_* exports%s. With WINMAC_GPU=metal there is "
              "no D3D12 for the overlay to draw on, so expect no overlay there; with WINMAC_GPU=d3d12 it uses its window "
              "(or the game's frame with in_frame=1). Everything else works without the overlay",
              host, mode, reg ? " (only some of them)" : "");
    }
}

// ---- for overlay.cpp
void frameInFrameSetting(bool on) { g_inFrame = on; }  // the hook goes in from the overlay's thread (frameInFrameNow)
void phonePictureSet(const uint32_t* px, int w, int h) {  // overlay.cpp: the picture of the phone's layer, or none (px null)
    {
        std::lock_guard<std::mutex> lock(g_phonePicMx);
        if (!px || w != 512 || h != 1024) g_phonePicPx.clear();
        else g_phonePicPx.assign(px, px + static_cast<size_t>(w) * h);
        g_phonePicSerial++;
        g_phoneHasPic = !g_phonePicPx.empty();
    }
}
std::string phoneScreenStatus() {  // the console's `phone`
    char b[240];
    const ULONGLONG last = g_phoneLastEnd.load();
    snprintf(b, sizeof(b), "phone screen: %s; target %s; %s; %d pictures drawn", g_phoneTrack.load() ? "watching" : "not watching",
             g_phoneRt.load() ? "found" : "not seen", last && GetTickCount64() - last < 700 ? "open" : "not open", g_phoneInjected.load());
    return b;
}
VH_API BOOL phoneScreenShow(int layer) {
    if (!ensureHooks() || !hookPhoneScreen()) return FALSE;
    g_phoneTrack = true;
    return phoneScreenLayer(layer) ? TRUE : FALSE;
}
VH_API BOOL phoneScreenOpen() {
    if (!ensureHooks() || !hookPhoneScreen()) return FALSE;
    g_phoneTrack = true;  // from now on the phone's UI pass is looked for
    const ULONGLONG last = g_phoneLastEnd.load();
    return last && GetTickCount64() - last < 700;
}
bool frameInFrameNow() {
    if (g_wmOn && GetTickCount64() - g_wmTick.load() < 2000) return true;  // WinMac's Metal mode takes the picture
    if (g_inFrame && !g_hooked) ensureHooks();
    return g_inFrame && g_hooked && GetTickCount64() - g_lastPresent.load() < 2000 && !g_chain.overlayBroken;
}
void framePicture(const uint32_t* px, int bw, int bh, RECT box, int cw, int ch) {
    std::lock_guard<std::mutex> lock(g_picLock);
    if (!px || bw <= 0 || bh <= 0) {
        if (g_pic.empty()) return;
        g_pic.clear();
    } else {
        g_pic.assign(px, px + static_cast<size_t>(bw) * bh);
        g_picBox = box, g_picCW = cw, g_picCH = ch;
    }
    g_picSerial++;
}
// A request for PATH (absolute, or relative to ViceHook's folder); its id, or 0 when it is refused: no hooked swap chain,
// a path that isn't a .png in a folder that exists, or 8 requests waiting already
int shotAsk(const std::wstring& given, bool overlay) {
    if (given.empty() || given.size() >= MAX_PATH * 2) return 0;
    std::wstring path = given;
    if (path.size() < 2 || (path[1] != L':' && path[0] != L'\\' && path[0] != L'/')) path = vhDir() + L"\\" + path;
    const size_t dot = path.rfind(L'.'), slash = path.find_last_of(L"\\/");
    if (dot == std::wstring::npos || slash == std::wstring::npos || dot < slash || _wcsicmp(path.c_str() + dot, L".png") != 0) return 0;
    const DWORD dir = GetFileAttributesW(path.substr(0, slash).c_str());
    if (dir == INVALID_FILE_ATTRIBUTES || !(dir & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    if (!ensureHooks() || !g_hooked) return 0;
    std::lock_guard<std::mutex> lock(g_shotLock);
    const ULONGLONG now = GetTickCount64();
    int waiting = 0;
    for (auto& r : g_shots) {
        if (r.state == 0 && now - r.asked > kShotWaitMs) r.state = -1;  // no frame took it
        waiting += r.state == 0 || r.state == 2;
    }
    if (waiting >= 8) return 0;
    while (g_shots.size() >= 64 && g_shots.front().state != 0 && g_shots.front().state != 2) g_shots.erase(g_shots.begin());
    const int id = g_shotNext++;
    g_shots.push_back({id, path, overlay, now});
    return id;
}
bool frameShot() { return shotAsk(L"ViceFrame.png", true) != 0; }
void frameDrop(HMODULE module) {
    std::lock_guard<std::recursive_mutex> lock(g_cbLock);
    g_callbacks.erase(std::remove_if(g_callbacks.begin(), g_callbacks.end(),
                                     [&](const Callback& c) { return c.module == module; }),
                      g_callbacks.end());
}

// ---- exports
VH_API int presentRegister(VhPresentFn fn, void* ctx) {
    if (!fn) return 0;
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(fn), &m);
    if (!ensureHooks()) return 0;
    std::lock_guard<std::recursive_mutex> lock(g_cbLock);
    g_callbacks.push_back({g_nextId, m, fn, ctx});
    return g_nextId++;
}
VH_API BOOL presentUnregister(int id) {
    std::lock_guard<std::recursive_mutex> lock(g_cbLock);
    for (auto it = g_callbacks.begin(); it != g_callbacks.end(); ++it)
        if (it->id == id) return g_callbacks.erase(it), TRUE;
    return FALSE;
}
VH_API int captureScreen(const char* utf8Path, BOOL overlay) {
    if (!utf8Path || !*utf8Path) return 0;
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8Path, -1, nullptr, 0);
    if (n <= 1) return 0;
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8Path, -1, w.data(), n);
    w.resize(static_cast<size_t>(n) - 1);
    const int id = shotAsk(w, overlay != FALSE);
    if (!id) vhLog("captureScreen: refused for %s (a .png in a folder that exists, a swap chain ViceHook hooks, and fewer than 8 waiting)", utf8Path);
    return id;
}
VH_API int captureScreenState(int id) {
    std::lock_guard<std::mutex> lock(g_shotLock);
    for (auto& r : g_shots)
        if (r.id == id) {
            if (r.state == 0 && GetTickCount64() - r.asked > kShotWaitMs) r.state = -1;
            return r.state == 2 ? 0 : r.state;  // being written is still waiting: the file is complete only at 1
        }
    return -1;
}
VH_API BOOL presentSeen() { return g_hooked && GetTickCount64() - g_lastPresent.load() < 2000; }
