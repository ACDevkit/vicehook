// The 2D overlay plugins draw with (drawRect / drawText / drawImage) and the
// notifications (showNotification).
//
// GTA VI's scripts have no drawing natives (its UI is data-bound), so ViceHook
// draws on its own: a click-through, layered, topmost window owned by the
// window the player is looking at, painted with Direct2D/DirectWrite into a
// premultiplied DIB and shown with UpdateLayeredWindow. VIctory and larp run
// borderless (never exclusive full screen), so the window shows above the game.
// It is hidden whenever the draw list is empty, so it costs nothing while no
// menu is open.
//
// Which window it covers is decided every time, not once: the foreground
// window, when it belongs to this process. (It used to pick the biggest window
// once at start and show only while that one stayed in front, so a game that
// swaps its window, or has a second big one, in full screen never showed it.)
// It works in physical pixels (per-monitor DPI), so it lines up on any monitor,
// and it logs what it picked, where it was placed and, while hidden, why.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace {

enum Kind { RECT_, TEXT_, IMAGE_ };
struct Item {
    Kind kind;
    float x, y, w, h;  // text: x, y, -, size
    uint32_t rgba;     // image: opacity in the low byte
    int align;         // image: texture id
    std::wstring str;
    bool operator==(const Item& o) const {
        return kind == o.kind && x == o.x && y == o.y && w == o.w && h == o.h && rgba == o.rgba && align == o.align &&
               str == o.str;
    }
};

std::mutex g_lock;
std::vector<Item> g_building;   // script thread
std::vector<Item> g_published;  // read by the overlay thread
bool g_dirty;
HANDLE g_wake;

// Textures: paths from createTexture (any thread), decoded on the overlay thread.
struct Picture {  // a decoded image: premultiplied BGRA, top-down
    std::vector<uint32_t> px;
    int w = 0, h = 0;
};
struct Texture {
    std::wstring path;
    ID2D1Bitmap* bitmap = nullptr;
    std::shared_ptr<Picture> picture;  // for the painter without Direct2D
    bool failed = false;
};
std::mutex g_texLock;
std::vector<Texture> g_textures;

struct Toast {
    std::wstring text;
    ULONGLONG until;
};
std::mutex g_toastLock;
std::vector<Toast> g_toasts;
constexpr ULONGLONG kToastMs = 4500, kFadeMs = 400;

std::wstring wide(const char* utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring s(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s.data(), n);
    return s;
}

// ---- Which window to cover -------------------------------------------------------------------------

enum class Why { Ok, NothingToDraw, NoForeground, OtherProcess, OwnWindow, Hidden, Minimized, Small };

bool ownClass(HWND h) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    return wcscmp(cls, L"ConsoleWindowClass") == 0 || wcscmp(cls, L"ViceHookOverlay") == 0;
}

// The window to draw over right now: the one in front, if it is one of this process's. While a small window of
// ours (a dialog) is in front, the last one stays. Null, with the reason, when nothing of ours is in front.
HWND pickTarget(HWND last, Why* why) {
    HWND fg = GetForegroundWindow();
    if (!fg) { *why = Why::NoForeground; return nullptr; }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid != GetCurrentProcessId()) { *why = Why::OtherProcess; return nullptr; }
    if (ownClass(fg)) { *why = Why::OwnWindow; return nullptr; }
    if (!IsWindowVisible(fg)) { *why = Why::Hidden; return nullptr; }
    if (IsIconic(fg)) { *why = Why::Minimized; return nullptr; }
    RECT cr{};
    GetClientRect(fg, &cr);
    if (cr.right < 320 || cr.bottom < 180) {
        if (last && IsWindow(last) && IsWindowVisible(last) && !IsIconic(last)) { *why = Why::Ok; return last; }
        *why = Why::Small;
        return nullptr;
    }
    *why = Why::Ok;
    return fg;
}

UINT dpiOf(HWND h) {
    using Fn = UINT(WINAPI*)(HWND);
    static Fn fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    return fn && h ? fn(h) : 0;
}

// What is in front, for the log: window, class, size, and the program it belongs to.
void describeForeground(char* out, size_t n) {
    HWND fg = GetForegroundWindow();
    if (!fg) { snprintf(out, n, "no window"); return; }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    wchar_t cls[64] = {}, exe[MAX_PATH] = {};
    GetClassNameW(fg, cls, 64);
    if (HANDLE ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        DWORD len = MAX_PATH;
        if (QueryFullProcessImageNameW(ph, 0, exe, &len)) {
            wchar_t* slash = wcsrchr(exe, L'\\');
            if (slash) wmemmove(exe, slash + 1, wcslen(slash));
        }
        CloseHandle(ph);
    }
    RECT wr{};
    GetWindowRect(fg, &wr);
    snprintf(out, n, "window %p, class %ls, %ldx%ld, process %lu %ls (this game is %lu)", static_cast<void*>(fg), cls,
             wr.right - wr.left, wr.bottom - wr.top, static_cast<unsigned long>(pid), exe,
             static_cast<unsigned long>(GetCurrentProcessId()));
}

const char* whyText(Why w) {
    switch (w) {
        case Why::NoForeground: return "no window is in front";
        case Why::OtherProcess: return "another program's window is in front";
        case Why::OwnWindow: return "ViceHook's own console or overlay window is in front";
        case Why::Hidden: return "the window in front is not visible";
        case Why::Minimized: return "the window in front is minimized";
        case Why::Small: return "the window in front is too small to be the game";
        default: return "";
    }
}

// Physical pixels, so the overlay covers the window exactly on any monitor and at any scaling: coordinates the
// window reports to a DPI-unaware thread are scaled by the main monitor's setting, and on a second monitor with
// another scaling they land somewhere else. A file named overlay-legacy-dpi.txt beside ViceHook.dll turns this off.
bool setPerMonitorDpi() {
    if (GetFileAttributesW((vhDir() + L"\\overlay-legacy-dpi.txt").c_str()) != INVALID_FILE_ATTRIBUTES) {
        vhLog("overlay: overlay-legacy-dpi.txt found, the overlay keeps the old DPI handling");
        return false;
    }
    using Fn = HANDLE(WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    return fn && fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4))) != nullptr;
}

HWND makeOverlay(HWND owner, HINSTANCE inst) {
    const DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    HWND w = CreateWindowExW(ex, L"ViceHookOverlay", L"ViceHook", WS_POPUP, 0, 0, 1, 1, owner, nullptr, inst, nullptr);
    if (!w && owner) {
        vhLog("overlay: could not create the window over %p (error %lu), trying without an owner", static_cast<void*>(owner),
              static_cast<unsigned long>(GetLastError()));
        w = CreateWindowExW(ex, L"ViceHookOverlay", L"ViceHook", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    }
    if (!w) vhLog("overlay: could not create the window (error %lu)", static_cast<unsigned long>(GetLastError()));
    return w;
}

// One line about where the overlay went: the window it covers, its monitor, and where Windows really put it.
void logPlacement(const char* what, HWND target, HWND overlay, POINT org, int w, int h) {
    wchar_t cls[64] = {};
    GetClassNameW(target, cls, 64);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST), &mi);
    RECT ow{};
    GetWindowRect(overlay, &ow);
    const bool off = ow.left != org.x || ow.top != org.y || ow.right - ow.left != w || ow.bottom - ow.top != h;
    vhLog("overlay: %s window %p (class %ls, %dx%d at %ld,%ld, monitor %ldx%ld at %ld,%ld, dpi %u, style 0x%08lX); overlay "
          "%ldx%ld at %ld,%ld, %s%s",
          what, static_cast<void*>(target), cls, w, h, org.x, org.y, mi.rcMonitor.right - mi.rcMonitor.left,
          mi.rcMonitor.bottom - mi.rcMonitor.top, mi.rcMonitor.left, mi.rcMonitor.top, dpiOf(target),
          static_cast<unsigned long>(GetWindowLongW(target, GWL_STYLE)), ow.right - ow.left, ow.bottom - ow.top, ow.left,
          ow.top, IsWindowVisible(overlay) ? "visible" : "NOT visible", off ? ", NOT where it was asked to go" : "");
}

D2D1_COLOR_F colour(uint32_t rgba) {
    return D2D1::ColorF(((rgba >> 24) & 0xFF) / 255.f, ((rgba >> 16) & 0xFF) / 255.f, ((rgba >> 8) & 0xFF) / 255.f,
                        (rgba & 0xFF) / 255.f);
}

ID2D1Bitmap* decode(ID2D1RenderTarget* rt, IWICImagingFactory* wic, const std::wstring& path) {
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    ID2D1Bitmap* bmp = nullptr;
    if (wic && SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeMedianCut)))
        rt->CreateBitmapFromWicBitmap(conv, nullptr, &bmp);
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    return bmp;
}

ID2D1Bitmap* texture(ID2D1RenderTarget* rt, IWICImagingFactory* wic, int id) {
    std::wstring path;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (id < 0 || id >= static_cast<int>(g_textures.size())) return nullptr;
        auto& t = g_textures[id];
        if (t.bitmap || t.failed) return t.bitmap;
        path = t.path;
    }
    ID2D1Bitmap* bmp = decode(rt, wic, path);
    if (!bmp) vhLog("overlay: could not decode texture %d", id);
    std::lock_guard<std::mutex> lock(g_texLock);
    g_textures[id].bitmap = bmp;
    g_textures[id].failed = !bmp;
    return bmp;
}

// Paints a draw list on a w x h target (between BeginDraw and EndDraw).
void paint(ID2D1RenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, const std::vector<Item>& items, int w,
           int h) {
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    ID2D1SolidColorBrush* brush = nullptr;
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush);
    if (!brush) return;
    for (auto& it : items) {
        if (it.kind == IMAGE_) {
            ID2D1Bitmap* bmp = texture(rt, wic, it.align);
            if (!bmp) continue;
            D2D1_SIZE_F sz = bmp->GetSize();
            float x = it.x * w, y = it.y * h, bw = it.w * w;
            float bh = it.h > 0 ? it.h * h : sz.width > 0 ? bw * sz.height / sz.width : 0;
            rt->DrawBitmap(bmp, D2D1::RectF(x, y, x + bw, y + bh), (it.rgba & 0xFF) / 255.f,
                           D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            continue;
        }
        brush->SetColor(colour(it.rgba));
        if (it.kind == RECT_) {
            rt->FillRectangle(D2D1::RectF(it.x * w, it.y * h, (it.x + it.w) * w, (it.y + it.h) * h), brush);
            continue;
        }
        IDWriteTextFormat* fmt = nullptr;
        float px = std::max(6.f, it.h * h);
        if (FAILED(dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, px, L"en-us", &fmt)))
            continue;
        fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt->SetTextAlignment(it.align == 1   ? DWRITE_TEXT_ALIGNMENT_CENTER
                              : it.align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                              : DWRITE_TEXT_ALIGNMENT_LEADING);
        float x = it.x * w, y = it.y * h, span = static_cast<float>(w);
        D2D1_RECT_F box = it.align == 1   ? D2D1::RectF(x - span, y, x + span, y + px * 2)
                          : it.align == 2 ? D2D1::RectF(x - span, y, x, y + px * 2)
                                          : D2D1::RectF(x, y, x + span, y + px * 2);
        rt->DrawText(it.str.c_str(), static_cast<UINT32>(it.str.size()), fmt, box, brush);
        fmt->Release();
    }
    brush->Release();
}

// ---- Painting without Direct2D -----------------------------------------------------------------------
// Wine on macOS (CrossOver with D3DMetal) makes no Direct2D DC target of either type: its Direct2D draws through
// Direct3D 10, which is not there. The draw list is then painted by hand into the overlay's DIB (top-down,
// premultiplied BGRA): rectangles and images are blended, and text is drawn by GDI, white on black, into a picture
// of its own whose brightness is the text's coverage.
struct Soft {
    uint32_t* px = nullptr;  // the overlay's DIB
    int w = 0, h = 0;
    HDC dc = nullptr;  // the text's picture
    HBITMAP dib = nullptr;
    uint32_t* text = nullptr;
    int tw = 0, th = 0;
    std::vector<std::pair<int, HFONT>> fonts;  // by pixel size
};

// A premultiplied colour over a pixel.
inline void over(uint32_t& d, uint32_t b, uint32_t g, uint32_t r, uint32_t a) {
    const uint32_t k = 255 - a;
    const uint32_t nb = (d & 0xFF) * k / 255 + b, ng = ((d >> 8) & 0xFF) * k / 255 + g,
                   nr = ((d >> 16) & 0xFF) * k / 255 + r, na = (d >> 24) * k / 255 + a;
    d = std::min<uint32_t>(nb, 255) | std::min<uint32_t>(ng, 255) << 8 | std::min<uint32_t>(nr, 255) << 16 |
        std::min<uint32_t>(na, 255) << 24;
}

void softRect(Soft& s, const Item& it) {
    const int x0 = std::clamp(static_cast<int>(std::lround(it.x * s.w)), 0, s.w),
              x1 = std::clamp(static_cast<int>(std::lround((it.x + it.w) * s.w)), 0, s.w),
              y0 = std::clamp(static_cast<int>(std::lround(it.y * s.h)), 0, s.h),
              y1 = std::clamp(static_cast<int>(std::lround((it.y + it.h) * s.h)), 0, s.h);
    const uint32_t a = it.rgba & 0xFF, r = (it.rgba >> 24) * a / 255, g = ((it.rgba >> 16) & 0xFF) * a / 255,
                   b = ((it.rgba >> 8) & 0xFF) * a / 255;
    for (int y = y0; y < y1; y++) {
        uint32_t* row = s.px + static_cast<size_t>(y) * s.w;
        if (a == 255) std::fill(row + x0, row + x1, b | g << 8 | r << 16 | 0xFF000000u);
        else for (int x = x0; x < x1; x++) over(row[x], b, g, r, a);
    }
}

HFONT softFont(Soft& s, int px) {
    for (auto& f : s.fonts) if (f.first == px) return f.second;
    HFONT font = CreateFontW(-px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (s.fonts.size() >= 64) {  // sizes follow the window's height: a resize brings new ones
        for (auto& f : s.fonts) DeleteObject(f.second);
        s.fonts.clear();
    }
    s.fonts.push_back({px, font});
    return font;
}

void softText(Soft& s, const Item& it) {
    if (it.str.empty()) return;
    if (!s.dc) s.dc = CreateCompatibleDC(nullptr);
    if (!s.dc) return;
    const int px = static_cast<int>(std::max(6.f, it.h * s.h) + 0.5f);
    HFONT font = softFont(s, px);
    if (!font) return;
    HGDIOBJ oldFont = SelectObject(s.dc, font);
    SIZE sz{};
    GetTextExtentPoint32W(s.dc, it.str.c_str(), static_cast<int>(it.str.size()), &sz);
    const int tw = std::min<int>(sz.cx + 4, 16384), th = std::min<int>(sz.cy + 2, 4096);
    if (tw > s.tw || th > s.th) {
        const int nw = std::max(tw, s.tw), nh = std::max(th, s.th);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB};
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(s.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib) { SelectObject(s.dc, oldFont); return; }
        SelectObject(s.dc, dib);
        if (s.dib) DeleteObject(s.dib);
        s.dib = dib;
        s.text = static_cast<uint32_t*>(bits);
        s.tw = nw;
        s.th = nh;
    }
    for (int y = 0; y < th; y++) memset(s.text + static_cast<size_t>(y) * s.tw, 0, static_cast<size_t>(tw) * 4);
    SetBkMode(s.dc, TRANSPARENT);
    SetTextColor(s.dc, RGB(255, 255, 255));
    TextOutW(s.dc, 2, 1, it.str.c_str(), static_cast<int>(it.str.size()));
    GdiFlush();
    SelectObject(s.dc, oldFont);
    const int x0 = static_cast<int>(std::lround(it.x * s.w)) - (it.align == 1 ? sz.cx / 2 : it.align == 2 ? sz.cx : 0) - 2,
              y0 = static_cast<int>(std::lround(it.y * s.h)) - 1;
    const uint32_t a = it.rgba & 0xFF, r = it.rgba >> 24, g = (it.rgba >> 16) & 0xFF, b = (it.rgba >> 8) & 0xFF;
    for (int ty = 0; ty < th; ty++) {
        const int y = y0 + ty;
        if (y < 0 || y >= s.h) continue;
        const uint32_t* src = s.text + static_cast<size_t>(ty) * s.tw;
        uint32_t* row = s.px + static_cast<size_t>(y) * s.w;
        for (int tx = 0; tx < tw; tx++) {
            const int x = x0 + tx;
            const uint32_t cover = (src[tx] >> 8) & 0xFF;
            if (!cover || x < 0 || x >= s.w) continue;
            const uint32_t ca = cover * a / 255;
            over(row[x], b * ca / 255, g * ca / 255, r * ca / 255, ca);
        }
    }
}

std::shared_ptr<Picture> softDecode(IWICImagingFactory* wic, const std::wstring& path) {
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    std::shared_ptr<Picture> out;
    UINT w = 0, h = 0;
    if (wic && SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeMedianCut)) &&
        SUCCEEDED(conv->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 8192 && h <= 8192) {
        auto p = std::make_shared<Picture>();
        p->px.resize(static_cast<size_t>(w) * h);
        p->w = static_cast<int>(w);
        p->h = static_cast<int>(h);
        if (SUCCEEDED(conv->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(p->px.data())))) out = p;
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    return out;
}

std::shared_ptr<Picture> softTexture(IWICImagingFactory* wic, int id) {
    std::wstring path;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (id < 0 || id >= static_cast<int>(g_textures.size())) return nullptr;
        auto& t = g_textures[id];
        if (t.picture || t.failed) return t.picture;
        path = t.path;
    }
    std::shared_ptr<Picture> p = softDecode(wic, path);
    if (!p) vhLog("overlay: could not decode texture %d", id);
    std::lock_guard<std::mutex> lock(g_texLock);
    g_textures[id].picture = p;
    g_textures[id].failed = !p;
    return p;
}

void softImage(Soft& s, const Picture& p, const Item& it) {
    const float x = it.x * s.w, y = it.y * s.h, bw = it.w * s.w;
    const float bh = it.h > 0 ? it.h * s.h : bw * p.h / p.w;
    if (bw <= 0 || bh <= 0) return;
    const int x0 = std::max(0, static_cast<int>(std::floor(x))), x1 = std::min(s.w, static_cast<int>(std::ceil(x + bw))),
              y0 = std::max(0, static_cast<int>(std::floor(y))), y1 = std::min(s.h, static_cast<int>(std::ceil(y + bh)));
    const uint32_t opacity = it.rgba & 0xFF;
    for (int dy = y0; dy < y1; dy++) {
        // Bilinear, the picture's edge texels repeated.
        const float v = std::clamp((dy + 0.5f - y) / bh * p.h - 0.5f, 0.f, p.h - 1.f);
        const int v0 = static_cast<int>(v), v1 = std::min(v0 + 1, p.h - 1);
        const uint32_t fv = static_cast<uint32_t>((v - v0) * 256);
        uint32_t* row = s.px + static_cast<size_t>(dy) * s.w;
        for (int dx = x0; dx < x1; dx++) {
            const float u = std::clamp((dx + 0.5f - x) / bw * p.w - 0.5f, 0.f, p.w - 1.f);
            const int u0 = static_cast<int>(u), u1 = std::min(u0 + 1, p.w - 1);
            const uint32_t fu = static_cast<uint32_t>((u - u0) * 256);
            const uint32_t c00 = p.px[static_cast<size_t>(v0) * p.w + u0], c10 = p.px[static_cast<size_t>(v0) * p.w + u1],
                           c01 = p.px[static_cast<size_t>(v1) * p.w + u0], c11 = p.px[static_cast<size_t>(v1) * p.w + u1];
            uint32_t c[4];
            for (int k = 0; k < 4; k++) {
                const uint32_t top = ((c00 >> (8 * k)) & 0xFF) * (256 - fu) + ((c10 >> (8 * k)) & 0xFF) * fu,
                               bottom = ((c01 >> (8 * k)) & 0xFF) * (256 - fu) + ((c11 >> (8 * k)) & 0xFF) * fu;
                c[k] = ((top * (256 - fv) + bottom * fv) >> 16) * opacity / 255;
            }
            if (c[3]) over(row[dx], c[0], c[1], c[2], c[3]);
        }
    }
}

// Paints a draw list on the w x h picture `s.px`.
void paintSoft(Soft& s, IWICImagingFactory* wic, const std::vector<Item>& items) {
    std::fill(s.px, s.px + static_cast<size_t>(s.w) * s.h, 0u);
    for (auto& it : items) {
        if (it.kind == RECT_) softRect(s, it);
        else if (it.kind == TEXT_) softText(s, it);
        else if (auto p = softTexture(wic, it.align)) softImage(s, *p, it);
    }
}

DWORD WINAPI overlayThread(void*) {
    const bool perMonitor = setPerMonitorDpi();
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ViceHookOverlay";
    RegisterClassW(&wc);

    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dw = nullptr;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dw)))) {
        vhLog("overlay: Direct2D unavailable");
        d2d = nullptr;
    }
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        vhLog("overlay: no Windows Imaging Component, images are off");
    // Software: the picture ends up in a DIB in memory anyway, and a hardware target would render on the GPU and
    // read every repaint back (a 4K frame is 33 MB), competing with the layer's own GPU work for nothing.
    // 96 dpi: one unit is one pixel whatever this thread's DPI awareness (the layout below is in pixels).
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                              96.f, 96.f);
    ID2D1DCRenderTarget* rt = nullptr;
    if (d2d && FAILED(d2d->CreateDCRenderTarget(&props, &rt))) {
        props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
        rt = nullptr;
    }
    if (d2d && !rt && FAILED(d2d->CreateDCRenderTarget(&props, &rt))) rt = nullptr;
    // Without a Direct2D target (Wine on macOS) the list is painted by hand (`paintSoft`).
    if (rt) rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    else vhLog("overlay: no Direct2D DC target, painting without Direct2D");
    Soft soft;
    void* dibBits = nullptr;

    HWND overlay = nullptr, target = nullptr;
    HDC mem = CreateCompatibleDC(nullptr);
    HBITMAP dib = nullptr;
    int dibW = 0, dibH = 0;
    bool shown = false;
    std::vector<Item> items;
    Why lastWhy = Why::Ok;
    HWND lastFg = nullptr, placedOn = nullptr;
    POINT placedAt{-32768, -32768};
    int placedW = 0, placedH = 0, placedLogs = 0, routineLogs = 0, oddLogs = 0, failures = 0;
    ULONGLONG raisedAt = 0;
    POINT lastOrg{-32768, -32768};
    vhLog("overlay: ready, covering the window in front (per-monitor DPI %s)", perMonitor ? "on" : "off");

    for (;;) {
        WaitForSingleObject(g_wake, 250);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        bool dirty;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            dirty = g_dirty;
            g_dirty = false;
            if (dirty) items = g_published;
        }
        const ULONGLONG now = GetTickCount64();
        if (items.empty()) lastWhy = Why::Ok;  // the next time a menu can't be seen, say why again

        // Which window to cover, decided every time.
        Why why = Why::NothingToDraw;
        HWND want = items.empty() ? nullptr : pickTarget(target, &why);
        if (!want) {
            if (shown) ShowWindow(overlay, SW_HIDE);
            shown = false;
            // Say why the menu can't be seen, once per reason and window in front. Another program being in front is
            // routine (alt-tab), so that is logged a few times only; anything else a few more.
            HWND fgNow = GetForegroundWindow();
            const bool routine = why == Why::OtherProcess || why == Why::NoForeground;
            int& logged = routine ? routineLogs : oddLogs;
            if (!items.empty() && (why != lastWhy || fgNow != lastFg) && logged < (routine ? 5 : 10)) {
                lastWhy = why;
                lastFg = fgNow;
                logged++;
                char fg[320];
                describeForeground(fg, sizeof fg);
                vhLog("overlay: a menu is drawn but not shown: %s (in front: %s)", whyText(why), fg);
            }
            continue;
        }
        if (want != target || !overlay || !IsWindow(overlay)) {
            if (overlay) DestroyWindow(overlay);
            // After three failures in a row the window is made without an owner.
            overlay = makeOverlay(failures >= 3 ? nullptr : want, wc.hInstance);
            shown = false;
            if (!overlay) { target = nullptr; continue; }
            target = want;
        }

        RECT cr;
        if (!GetClientRect(target, &cr)) continue;
        POINT org{0, 0};
        ClientToScreen(target, &org);
        int w = std::min<LONG>(cr.right, 16384), h = std::min<LONG>(cr.bottom, 16384);
        if (w <= 0 || h <= 0) continue;
        // Repaint on a new list, on coming back into view, or when the window moved or resized.
        bool moved = org.x != lastOrg.x || org.y != lastOrg.y || w != dibW || h != dibH;
        lastOrg = org;
        if (!dirty && shown && !moved) {
            // Keep it above the game: a window made topmost after this one would otherwise cover it.
            if (now - raisedAt >= 500) {
                SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                raisedAt = now;
            }
            continue;
        }
        if (w != dibW || h != dibH) {
            if (dib) DeleteObject(dib);
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
            dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &dibBits, nullptr, 0);
            if (!dib) {
                vhLog("overlay: could not make a %dx%d picture (error %lu)", w, h, static_cast<unsigned long>(GetLastError()));
                dibW = dibH = 0;
                continue;
            }
            SelectObject(mem, dib);
            dibW = w;
            dibH = h;
        }
        if (rt) {
            RECT all{0, 0, w, h};
            rt->BindDC(mem, &all);
            rt->BeginDraw();
            paint(rt, dw, wic, items, w, h);
            rt->EndDraw();
        } else {
            GdiFlush();
            soft.px = static_cast<uint32_t*>(dibBits);
            soft.w = w;
            soft.h = h;
            paintSoft(soft, wic, items);
        }

        POINT src{0, 0};
        SIZE size{w, h};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (!UpdateLayeredWindow(overlay, nullptr, &org, &size, mem, &src, 0, &blend, ULW_ALPHA)) {
            vhLog("overlay: UpdateLayeredWindow failed (error %lu), making the window again", static_cast<unsigned long>(GetLastError()));
            failures++;
            DestroyWindow(overlay);
            overlay = nullptr;
            target = nullptr;
            shown = false;
            continue;
        }
        failures = 0;
        if (!shown) {
            ShowWindow(overlay, SW_SHOWNOACTIVATE);
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            raisedAt = now;
            shown = true;
            lastWhy = Why::Ok;
        }
        // One line each time it lands somewhere new (another window, a move, a resize), 20 at most.
        if ((target != placedOn || org.x != placedAt.x || org.y != placedAt.y || w != placedW || h != placedH) &&
            placedLogs++ < 20)
            logPlacement("covering", target, overlay, org, w, h);
        placedOn = target;
        placedAt = org;
        placedW = w;
        placedH = h;
    }
}

}  // namespace

void overlayStart() {
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE t = CreateThread(nullptr, 0, overlayThread, nullptr, 0, nullptr)) CloseHandle(t);
}

void overlayBeginFrame() { g_building.clear(); }

// Bottom left, newest at the bottom; each fades out at the end.
void overlayToasts() {
    std::lock_guard<std::mutex> lock(g_toastLock);
    ULONGLONG now = GetTickCount64();
    g_toasts.erase(std::remove_if(g_toasts.begin(), g_toasts.end(), [&](const Toast& t) { return now >= t.until; }),
                   g_toasts.end());
    float y = 0.86f;
    for (auto it = g_toasts.rbegin(); it != g_toasts.rend(); ++it, y -= 0.046f) {
        ULONGLONG left = it->until - now;
        float fade = left < kFadeMs ? static_cast<float>(left) / kFadeMs : 1.f;
        auto alpha = [&](uint32_t rgba) { return (rgba & 0xFFFFFF00) | static_cast<uint32_t>((rgba & 0xFF) * fade); };
        g_building.push_back({RECT_, 0.015f, y, 0.30f, 0.040f, alpha(0x0E1118E8), 0, {}});
        g_building.push_back({RECT_, 0.015f, y, 0.004f, 0.040f, alpha(0xFF3E9AFF), 0, {}});
        g_building.push_back({TEXT_, 0.026f, y + 0.009f, 0, 0.019f, alpha(0xF2F2F7FF), 0, it->text});
    }
}

void overlayEndFrame() {
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_building == g_published) return;  // nothing changed: no repaint
    g_published.swap(g_building);
    g_dirty = true;
    SetEvent(g_wake);
}

VH_API void drawRect(float x, float y, float w, float h, uint32_t rgba) {
    if ((rgba & 0xFF) == 0) return;
    g_building.push_back({RECT_, x, y, w, h, rgba, 0, {}});
}

VH_API void drawText(const char* utf8, float x, float y, float size, uint32_t rgba, int align) {
    if (!utf8 || (rgba & 0xFF) == 0) return;
    g_building.push_back({TEXT_, x, y, 0, size, rgba, align, wide(utf8)});
}

VH_API int createTexture(const char* utf8Path) {
    if (!utf8Path) return -1;
    std::wstring p = wide(utf8Path);
    bool relative = p.size() < 2 || (p[1] != L':' && p[0] != L'\\' && p[0] != L'/');
    if (relative) p = vhDir() + L"\\" + p;
    if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
        vhLog("createTexture: no file %s", utf8Path);
        return -1;
    }
    std::lock_guard<std::mutex> lock(g_texLock);
    g_textures.push_back({p});
    return static_cast<int>(g_textures.size() - 1);
}

VH_API void drawImage(int texture, float x, float y, float w, float h, float opacity) {
    auto a = static_cast<uint32_t>(std::clamp(opacity, 0.f, 1.f) * 255.f + 0.5f);
    if (texture < 0 || a == 0) return;
    g_building.push_back({IMAGE_, x, y, w, h, a, texture, {}});
}

VH_API void showNotification(const char* utf8) {
    if (!utf8 || !*utf8) return;
    std::lock_guard<std::mutex> lock(g_toastLock);
    if (g_toasts.size() >= 5) g_toasts.erase(g_toasts.begin());
    g_toasts.push_back({wide(utf8), GetTickCount64() + kToastMs});
}
