// The 2D overlay plugins draw with (drawRect / drawText / drawImage, and since 0.11.0 drawTextFont, drawPoly, drawLine,
// beginMask / endMask, drawImageAdd; after 0.14.2 createFont, getTextWidthFont, animated GIFs, drawImageFrame and
// getImageInfo) and the notifications (showNotification).
//
// GTA VI's scripts have no drawing natives (its UI is data-bound), so ViceHook
// draws on its own: a click-through, layered, topmost window over the game
// window, painted with Direct2D/DirectWrite into a premultiplied DIB and
// shown with UpdateLayeredWindow. VIctory runs borderless (never exclusive
// full screen), so the window shows above the game. It is hidden whenever the
// draw list is empty, so it costs nothing while no menu is open.
//
// The window has no owner on Windows. Owned by the game's window, made on this
// thread, it attached the two threads' input, and while it repainted Windows
// took the game for "not responding" and greyed it out: a black or white screen
// with only the menu, and freezes (Kerosene issue #47, found by DeVerino-DVR).
// Under Wine's X11 driver (native X11, XWayland, Gamescope), DWM doesn't exist
// and an unowned topmost window gets _NET_WM_STATE_ABOVE without
// WM_TRANSIENT_FOR, so EWMH window managers stack a borderless-fullscreen game
// (_NET_WM_STATE_FULLSCREEN) above it; there, the game window is its owner.
//
// Which window it covers is decided on every pass, not once: the window in
// front, when it is one of this process's (a game that swaps its window, or has
// a second big one, still gets the overlay). Another program in front (Discord
// on a second monitor) doesn't hide it while nothing of that program lies over
// the game's picture: the game is in plain view, the overlay stays on it, and
// pads still reach plugins (keyboard keys go to the program in front);
// gameInView() tells plugins. The overlay thread works in physical pixels
// (per-monitor DPI), so the window lines up on any monitor at any scaling, and
// it logs where it put the window and, while a menu is drawn but hidden, why.
// It is raised back to the top only when another window covers it.
//
// While a capture-based scaler (Lossless Scaling, Magpie) shows the game, the
// window is kept out of the scaler's capture and drawn over the scaled
// picture: the scaler copied the menu into its picture, so it showed twice
// (Kerosene issue #61).
//
// A repaint paints only the part that changed (src/overlay_dirty.h), into a
// software Direct2D target: the picture ends up in a DIB in memory anyway, and
// a hardware target would render on the GPU and read it back, a whole 4K frame
// for a highlight that moved.
//
// Where Direct2D has no DC render target (Wine, whose d2d1 needs a Direct3D 10
// device the prefix may not give it), the same list is painted in software:
// rectangles, polygons, lines and images straight into the DIB, text with GDI. Only the box around
// what is drawn is painted and shown (the window is moved and sized to it), so
// a small menu costs a small repaint, not a whole 4K frame.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite_1.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <deque>
#include <iterator>
#include <map>
#include <tuple>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "core.h"
#include "fontfile.h"
#include "gamepictures.h"
#include "overlay_anim.h"
#include "overlay_dirty.h"
#include "../sdk/inc/main.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace {

// POLY_ and LINE_ take their points from pts; MASK_ON_ opens a mask (beginMask), MASK_OFF_ closes it; ADD_ adds an
// image's light (drawImageAdd). LAYER_ (layerDraw: the layer in align, its version in font, the offset in x, y) and
// BLUR_ (drawBlur: its strength in pts[0]) never reach painting: overlayEndFrame puts a layer's items in its place and
// takes the blurs out for the present hook. GRAD_ (drawGradient): the second colour in align, across in font, the corner
// radius and line width (fractions of the window's height) in pts[0] and pts[1]. CLIP_ON_ (clipBegin) keeps what is
// drawn after it inside its rectangle until its CLIP_OFF_ (clipEnd).
enum Kind { RECT_, TEXT_, IMAGE_, POLY_, LINE_, MASK_ON_, MASK_OFF_, ADD_, LAYER_, BLUR_, GRAD_, CLIP_ON_, CLIP_OFF_ };
struct Item {
    Kind kind;
    float x, y, w, h;  // text: x, y, -, size; line: -, -, width, -
    uint32_t rgba;     // image: opacity in the low byte; additive image: the tint
    int align;         // image and additive image: texture id; mask: the grid's width
    std::wstring str;
    int font = 0;               // text: kFonts or createFont's; mask: the grid's height; image, additive image: the frame
    std::vector<float> pts;     // polygon: x,y pairs; line: x1,y1,x2,y2
    std::vector<uint8_t> mask;  // the grid, rows from the top; empty for a beginMask that was refused (a marker)
    bool operator==(const Item& o) const {
        return kind == o.kind && x == o.x && y == o.y && w == o.w && h == o.h && rgba == o.rgba && align == o.align &&
               str == o.str && font == o.font && pts == o.pts && mask == o.mask;
    }
};

// For getTextWidth: the text path, as the overlay thread found it (the game window is g_owner, below).
std::atomic<bool> g_softText{false};

std::mutex g_lock;
std::vector<Item> g_building;   // this frame's items so far, under g_buildLock: a plugin may draw from any thread
std::mutex g_buildLock;
// layerBegin to layerEnd on this thread: its draws go into the layer being recorded, not the frame
thread_local int t_recording = 0;
thread_local std::vector<Item> t_recorded;
void build(Item&& it) {
    if (t_recording) return t_recorded.push_back(std::move(it));
    std::lock_guard<std::mutex> lock(g_buildLock);
    g_building.push_back(std::move(it));
}
std::vector<Item> g_published;  // read by the overlay thread
bool g_dirty;
HANDLE g_wake;

// Textures: paths from createTexture (any thread), decoded on the overlay thread or the preload worker.
struct Texture {
    std::wstring path;
    gamepic::Request game{};
    ID2D1Bitmap* bitmap = nullptr;
    bool failed = false;
    uint64_t used = 0;  // the frame it was last drawn in
    // Decoded pixels (premultiplied BGRA, cw x ch): from preloadTextures until the bitmap is made of them, and kept for
    // drawImageAdd, which adds them on the CPU (additive). They count against kDecodedMax as a bitmap does.
    std::shared_ptr<const std::vector<uint32_t>> cpu;
    int cw = 0, ch = 0;
    bool additive = false;
    bool loading = false;  // queued for the preload worker
    bool drop = false;     // releaseTexture: the overlay thread frees it at the top of its next pass
    // createTextureFromPixels / setTexturePixels: the pixels themselves (premultiplied BGRA), no file. version counts
    // setTexturePixels: a bitmap made from older pixels is let go and made again.
    std::shared_ptr<const std::vector<uint32_t>> pixels;
    int pw = 0, ph = 0;
    uint32_t version = 0, made = 0;
    // An animated GIF (after 0.14.2): its frames as shown, premultiplied BGRA, info->w x info->h each, frame 0 the same
    // as cpu. A frame's pixels go once its bitmap is made (bitmap is frame 0's, more[f - 1] frame f's), unless
    // drawImageAdd uses them. All of it counts once against kDecodedMax, and goes with the bitmap.
    std::vector<std::shared_ptr<const std::vector<uint32_t>>> framePx;
    std::vector<ID2D1Bitmap*> more;
    // What it plays (any picture once decoded, or asked with getImageInfo; kept when the pixels go), and when it started
    // playing: the first drawImage after info was known.
    std::shared_ptr<const anim::Info> info;
    ULONGLONG start = 0;
};
std::mutex g_texLock;
std::vector<Texture> g_textures;
std::map<std::wstring, int> g_texIds;  // a path registered again (a plugin reloaded) keeps its id
// Decoded images kept (a 400 x 225 one is 360 KB; a plugin may show thousands): past this, the one drawn longest ago
// is let go and decoded again when next drawn. Never one drawn in the frame being painted.
constexpr size_t kDecodedMax = 64;
// An animated GIF's decoded frames, at most: past this, it keeps the frames that fit (and plays those).
constexpr size_t kAnimBytes = 64u << 20;
std::atomic<bool> g_anyAnimation{false};  // some texture has more than one frame: drawImage looks up which is up
uint64_t g_texFrame = 1;  // overlay thread: counts painted frames

// Open on the overlay thread. Both the overlay and preload worker can read the store.
enum class StoreState { Idle, Requested, Ready, Missing };
std::atomic<StoreState> g_gameStore{StoreState::Idle};

void openGamePictures() {
    if (g_gameStore != StoreState::Requested) return;
    const auto path = gamepic::storePath(vhDir());
    std::string why;
    const bool ok = !path.empty() && ttpf::open(path, &why);
    g_gameStore = ok ? StoreState::Ready : StoreState::Missing;
    if (ok) vhLog("previews: opened the game's UI texture store");
    else vhLog("previews: %s; local previews still available",
               path.empty() ? "ttdb_ui.ttpf not found (set VICEHOOK_GAME_DIR)" : why.c_str());
}

struct Toast {
    std::wstring text;
    ULONGLONG until;  // 0 until it can first be seen: plugins load, and may toast, about 45 s before the game's first
                      // frame, and the player may be in another window
};
std::mutex g_toastLock;
std::vector<Toast> g_toasts;
constexpr ULONGLONG kToastMs = 4500, kFadeMs = 400;
constexpr size_t kToastsShown = 5, kToastsQueued = 16;

// The user's locale for DirectWrite, so text in another script (ViceMenu's zh-CN) takes the user's glyph forms.
const wchar_t* userLocale() {
    static wchar_t name[LOCALE_NAME_MAX_LENGTH] = L"";
    if (!*name && !GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH)) wcscpy_s(name, L"en-us");
    return name;
}

std::wstring wide(const char* utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring s(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s.data(), n);
    return s;
}

HWND findGameWindow() {
    struct Best { HWND hwnd; long area; } best{nullptr, 0};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64];
        GetClassNameW(h, cls, 64);
        if (wcscmp(cls, L"ConsoleWindowClass") == 0 || wcscmp(cls, L"ViceHookOverlay") == 0) return TRUE;
        RECT r;
        GetClientRect(h, &r);
        long area = (r.right - r.left) * (r.bottom - r.top);
        auto b = reinterpret_cast<Best*>(p);
        if (area > b->area) *b = {h, area};
        return TRUE;
    }, reinterpret_cast<LPARAM>(&best));
    return best.hwnd;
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

// A file or a game preview as premultiplied BGRA. Copy the source under
// g_texLock, then decode outside the lock on the overlay or preload thread.
bool decodePixels(IWICImagingFactory* wic, const std::wstring& path, gamepic::Request game,
                  std::vector<uint32_t>& px, int& w, int& h) {
    if (game.key) {
        ttpf::Picture pic;
        std::string why;
        if (!gamepic::decode(game, pic, why)) {
            vhLog("previews: %016llX: %s", (unsigned long long)game.key, why.c_str());
            return false;
        }
        w = pic.width;
        h = pic.height;
        px = std::move(pic.bgra);
        return true;
    }
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    UINT cw = 0, ch = 0;
    bool ok = false;
    if (wic && SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnDemand, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeMedianCut)) &&
        SUCCEEDED(conv->GetSize(&cw, &ch)) && cw && ch) {
        px.resize(static_cast<size_t>(cw) * ch);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, cw * 4, cw * ch * 4, reinterpret_cast<BYTE*>(px.data())));
        w = static_cast<int>(cw);
        h = static_cast<int>(ch);
    }
    if (conv) conv->Release();
    if (frame) frame->Release();
    if (dec) dec->Release();
    return ok;
}

// ---- Animated GIFs (after 0.14.2) --------------------------------------------------------------------------------------
// A GIF of several frames plays when drawn: drawImage puts the frame that is up into its item, so a new frame repaints
// only the image's box. WIC decodes each frame as the file stores it (a rectangle, maybe of part of the picture), and
// src/overlay_anim.h draws them over each other as browsers show them. Only a file that starts "GIF8": anything else,
// and a GIF of one frame, decodes as before.

bool isGif(const std::wstring& path) {
    char head[4] = {};
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    const size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    return n == 4 && !memcmp(head, "GIF8", 4);
}

// A number from WIC's metadata (a byte, a 16-bit or a 32-bit one), or false.
bool metaUint(IWICMetadataQueryReader* q, const wchar_t* name, unsigned* out) {
    if (!q) return false;
    PROPVARIANT v;
    PropVariantInit(&v);
    bool ok = false;
    if (SUCCEEDED(q->GetMetadataByName(name, &v))) {
        ok = true;
        if (v.vt == VT_UI1) *out = v.bVal;
        else if (v.vt == VT_UI2) *out = v.uiVal;
        else if (v.vt == VT_UI4) *out = v.ulVal;
        else ok = false;
    }
    PropVariantClear(&v);
    return ok;
}

// How many times it plays, from its NETSCAPE2.0 (or ANIMEXTS1.0) block: 0 there is forever, and n plays n + 1 times,
// as browsers play it. Every application block is looked at, in order: many GIFs carry others before it (XMP, an ICC
// profile, content credentials), and WIC's /appext names only the first. -1: no such block here.
int gifLoopsIn(IWICMetadataQueryReader* q) {
    if (!q) return -1;
    // The application blocks by the names WIC gives them ("/appext", then the others'), in the file's order; if it
    // lists none, the first by its plain name.
    std::vector<std::wstring> blocks;
    IEnumString* names = nullptr;
    if (SUCCEEDED(q->GetEnumerator(&names)) && names) {
        LPOLESTR name = nullptr;
        ULONG got = 0;
        while (names->Next(1, &name, &got) == S_OK && got && name) {
            if (wcsstr(name, L"appext")) blocks.emplace_back(name);
            CoTaskMemFree(name);
            name = nullptr;
        }
        names->Release();
    }
    // Also by index, in case WIC lists one name for them all: a block that isn't there just isn't found.
    for (int i = 0; i < 16; ++i) {
        wchar_t name[24];
        if (i == 0) wcscpy_s(name, L"/appext");
        else swprintf(name, 24, L"/[%d]appext", i);
        if (std::find(blocks.begin(), blocks.end(), name) == blocks.end()) blocks.emplace_back(name);
    }
    int loops = -1;
    for (const std::wstring& b : blocks) {
        PROPVARIANT app, data;
        PropVariantInit(&app);
        PropVariantInit(&data);
        if (SUCCEEDED(q->GetMetadataByName((b + L"/application").c_str(), &app)) && app.vt == (VT_VECTOR | VT_UI1) &&
            app.caub.cElems == 11 &&
            (!memcmp(app.caub.pElems, "NETSCAPE2.0", 11) || !memcmp(app.caub.pElems, "ANIMEXTS1.0", 11)) &&
            SUCCEEDED(q->GetMetadataByName((b + L"/data").c_str(), &data)) && data.vt == (VT_VECTOR | VT_UI1) &&
            data.caub.cElems >= 4 && data.caub.pElems[0] >= 3 && data.caub.pElems[1] == 1) {
            const int n = data.caub.pElems[2] | data.caub.pElems[3] << 8;
            loops = n == 0 ? 0 : n + 1;
        }
        PropVariantClear(&app);
        PropVariantClear(&data);
        if (loops >= 0) break;
    }
    return loops;
}

using Frames = std::vector<std::shared_ptr<const std::vector<uint32_t>>>;

// An animated GIF: what it plays, and with `frames` its frames as shown. False for anything else (not a GIF, one
// frame, unreadable). Any thread with COM (the overlay, the preload worker, getImageInfo's caller).
bool decodeAnimation(IWICImagingFactory* wic, const std::wstring& path, anim::Info* info, Frames* frames) {
    if (!wic || path.empty() || !isGif(path)) return false;
    IWICBitmapDecoder* dec = nullptr;
    UINT n = 0;
    if (FAILED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                              &dec)) ||
        FAILED(dec->GetFrameCount(&n)) || n < 2) {
        if (dec) dec->Release();
        return false;
    }
    anim::Info out;
    unsigned sw = 0, sh = 0;
    IWICMetadataQueryReader* q = nullptr;
    if (SUCCEEDED(dec->GetMetadataQueryReader(&q))) {
        metaUint(q, L"/logscrdesc/Width", &sw);
        metaUint(q, L"/logscrdesc/Height", &sh);
    }
    out.loops = gifLoopsIn(q);  // -1 until found: the block may also come after the first frame's control block
    if (q) q->Release();
    Frames shown;
    std::unique_ptr<anim::Canvas> canvas;
    size_t keep = std::min<UINT>(n, 4096);
    bool ok = true;
    for (UINT i = 0; i < keep && ok; ++i) {
        IWICBitmapFrameDecode* fr = nullptr;
        IWICMetadataQueryReader* fq = nullptr;
        IWICFormatConverter* conv = nullptr;
        UINT fw = 0, fh = 0;
        ok = SUCCEEDED(dec->GetFrame(i, &fr)) && SUCCEEDED(fr->GetSize(&fw, &fh)) && fw && fh;
        unsigned left = 0, top = 0, delay = 0, disposal = 0;
        if (ok && SUCCEEDED(fr->GetMetadataQueryReader(&fq))) {
            if (out.loops < 0) out.loops = gifLoopsIn(fq);
            metaUint(fq, L"/imgdesc/Left", &left);
            metaUint(fq, L"/imgdesc/Top", &top);
            metaUint(fq, L"/grctlext/Delay", &delay);
            metaUint(fq, L"/grctlext/Disposal", &disposal);
        }
        if (ok && i == 0) {
            // The picture's size: the file's logical screen, else its first frame's. Then how many frames fit.
            out.w = static_cast<int>(sw ? sw : fw);
            out.h = static_cast<int>(sh ? sh : fh);
            ok = out.w <= 16384 && out.h <= 16384;
            const size_t each = static_cast<size_t>(out.w) * out.h * 4;
            if (ok && each * keep > kAnimBytes) {
                keep = std::max<size_t>(2, kAnimBytes / each);
                if (frames)
                    vhLog("overlay: %ls: %u frames of %dx%d are over %zu MB, so its first %zu play", path.c_str(), n,
                          out.w, out.h, kAnimBytes >> 20, keep);
            }
            if (ok && frames) canvas = std::make_unique<anim::Canvas>(out.w, out.h);
        }
        if (ok) out.delays.push_back(anim::delayMs(static_cast<int>(delay)));
        if (out.loops < 0 && i == 0) out.loops = 1;  // no NETSCAPE2.0 block by its first frame: it plays once
        if (ok && frames) {
            std::vector<uint32_t> px(static_cast<size_t>(fw) * fh);
            ok = SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
                 SUCCEEDED(conv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                            WICBitmapPaletteTypeMedianCut)) &&
                 SUCCEEDED(conv->CopyPixels(nullptr, fw * 4, fw * fh * 4, reinterpret_cast<BYTE*>(px.data())));
            if (ok) {
                anim::Patch patch{static_cast<int>(left), static_cast<int>(top), static_cast<int>(fw),
                                  static_cast<int>(fh), static_cast<int>(disposal), px.data()};
                shown.push_back(std::make_shared<const std::vector<uint32_t>>(canvas->add(patch)));
            }
        }
        if (conv) conv->Release();
        if (fq) fq->Release();
        if (fr) fr->Release();
    }
    dec->Release();
    if (!ok || out.delays.size() < 2) return false;
    out.finish();
    *info = std::move(out);
    if (frames) *frames = std::move(shown);
    return true;
}

// What a still picture plays: its size, one frame.
std::shared_ptr<const anim::Info> stillInfo(int w, int h) {
    auto i = std::make_shared<anim::Info>();
    i->w = w;
    i->h = h;
    i->delays = {0};
    i->finish();
    return i;
}

// Under g_texLock: keeps an animation's frames and what it plays on its texture (frame 0 also as its cpu pixels while
// it has no bitmap). Bitmaps already made for its frames stay: one may be in the batch Direct2D is drawing.
void keepAnimation(Texture& t, const anim::Info& info, Frames&& frames) {
    if (!t.info || t.info->frames() != info.frames()) t.info = std::make_shared<const anim::Info>(info);
    t.cw = info.w;
    t.ch = info.h;
    if (frames.empty()) return;
    if (t.more.size() != frames.size() - 1) {  // none yet (or another number of frames: a changed file)
        for (ID2D1Bitmap* b : t.more)
            if (b) b->Release();
        t.more.assign(frames.size() - 1, nullptr);
    }
    if (!t.bitmap) t.cpu = frames[0];
    t.framePx = std::move(frames);
    g_anyAnimation = true;
}

// Under g_texLock: lets go of a texture's decoded pixels and bitmaps (what it plays, and when it started, stay).
void freeDecoded(Texture& t) {
    if (t.bitmap) t.bitmap->Release();
    t.bitmap = nullptr;
    for (ID2D1Bitmap* b : t.more)
        if (b) b->Release();
    t.more.clear();
    t.cpu.reset();
    t.framePx.clear();
}

// Past kDecodedMax textures with a bitmap or decoded pixels, the ones drawn longest ago are let go (preloaded ones
// never drawn first). Never one drawn in the frame being painted. Overlay thread (it releases bitmaps), under
// g_texLock.
void evictTextures() {
    auto kept = [](const Texture& t) { return t.bitmap || t.cpu || !t.framePx.empty(); };
    for (size_t n = std::count_if(g_textures.begin(), g_textures.end(), kept); n > kDecodedMax; n--) {
        Texture* oldest = nullptr;
        for (auto& t : g_textures)
            if (kept(t) && t.used < g_texFrame && (!oldest || t.used < oldest->used)) oldest = &t;
        if (!oldest) break;  // all drawn this frame
        freeDecoded(*oldest);
    }
}

ID2D1Bitmap* texture(ID2D1RenderTarget* rt, IWICImagingFactory* wic, int id) {
    std::wstring path;
    gamepic::Request game;
    std::shared_ptr<const std::vector<uint32_t>> cpu;
    int cw = 0, ch = 0;
    std::shared_ptr<const std::vector<uint32_t>> pixels;
    int pw = 0, ph = 0;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (id < 0 || id >= static_cast<int>(g_textures.size())) return nullptr;
        auto& t = g_textures[id];
        t.used = g_texFrame;
        if (t.made != t.version) {  // new pixels: the bitmap of the old ones goes
            if (t.bitmap) t.bitmap->Release();
            t.bitmap = nullptr;
            t.failed = false;
            t.made = t.version;
        }
        if (t.bitmap || t.failed) return t.bitmap;
        path = t.path;
        pixels = t.pixels;
        pw = t.pw, ph = t.ph;
        game = t.game;
        cpu = t.cpu;
        cw = t.cw;
        ch = t.ch;
    }
    ID2D1Bitmap* bmp = nullptr;
    anim::Info info;
    Frames frames;
    if (!pixels && !cpu && !game.key && decodeAnimation(wic, path, &info, &frames)) {  // an animated GIF: all its frames
        cpu = frames[0];
        cw = info.w;
        ch = info.h;
    }
    if (pixels) {  // createTextureFromPixels / setTexturePixels
        const D2D1_BITMAP_PROPERTIES props =
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(rt->CreateBitmap(D2D1::SizeU(pw, ph), pixels->data(), static_cast<UINT32>(pw) * 4, props, &bmp))) bmp = nullptr;
    } else if (cpu || game.key) {
        // Prefer the preloaded pixels. Normal file textures keep their direct WIC path.
        std::vector<uint32_t> px;
        if (cpu || decodePixels(wic, path, game, px, cw, ch)) {
            const auto props =
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            rt->CreateBitmap(D2D1::SizeU(cw, ch), cpu ? cpu->data() : px.data(), cw * 4, props, &bmp);
        }
    } else {
        bmp = decode(rt, wic, path);
    }
    if (!bmp) vhLog("overlay: could not decode texture %d", id);
    std::lock_guard<std::mutex> lock(g_texLock);
    Texture& t = g_textures[id];
    t.bitmap = bmp;
    t.failed = !bmp;
    if (!frames.empty()) keepAnimation(t, info, std::move(frames));
    if (bmp && !t.info) {
        const D2D1_SIZE_U sz = bmp->GetPixelSize();
        t.info = stillInfo(static_cast<int>(sz.width), static_cast<int>(sz.height));
    }
    if (!t.additive) {  // the bitmap holds them now
        t.cpu.reset();
        if (!t.framePx.empty()) t.framePx[0].reset();
    }
    evictTextures();
    return bmp;
}

// An item's bitmap: its frame's, for an animated GIF (frame 0's is the texture's bitmap; the others are made when first
// drawn, and their pixels go then). Overlay thread.
ID2D1Bitmap* frameBitmap(ID2D1RenderTarget* rt, IWICImagingFactory* wic, int id, int frame) {
    ID2D1Bitmap* first = texture(rt, wic, id);
    if (!first || frame <= 0) return first;
    std::shared_ptr<const std::vector<uint32_t>> px;
    int w = 0, h = 0;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        Texture& t = g_textures[id];
        const int n = static_cast<int>(t.framePx.size());
        if (n < 2 || !t.info || static_cast<int>(t.more.size()) != n - 1) return first;
        frame %= n;
        if (frame == 0) return first;
        if (t.more[frame - 1]) return t.more[frame - 1];
        px = t.framePx[frame];
        w = t.info->w;
        h = t.info->h;
    }
    if (!px) return first;
    ID2D1Bitmap* bmp = nullptr;
    const auto props = D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    rt->CreateBitmap(D2D1::SizeU(w, h), px->data(), w * 4, props, &bmp);
    if (!bmp) return first;
    std::lock_guard<std::mutex> lock(g_texLock);
    Texture& t = g_textures[id];
    if (static_cast<int>(t.more.size()) != static_cast<int>(t.framePx.size()) - 1 || frame > static_cast<int>(t.more.size())) {
        bmp->Release();  // let go meanwhile (releaseTexture runs on this thread, so only a preload could): frame 0 now
        return first;
    }
    if (t.more[frame - 1]) {
        bmp->Release();
        return t.more[frame - 1];
    }
    t.more[frame - 1] = bmp;
    if (!t.additive) t.framePx[frame].reset();
    return bmp;
}

// drawImageAdd's pixels (decoded on the overlay thread when not preloaded), kept beside the bitmap. Null: none.
std::shared_ptr<const std::vector<uint32_t>> texturePixels(IWICImagingFactory* wic, int id, int* w, int* h, int frame = 0) {
    std::wstring path;
    gamepic::Request game;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (id < 0 || id >= static_cast<int>(g_textures.size())) return nullptr;
        auto& t = g_textures[id];
        t.used = g_texFrame;
        t.additive = true;
        if (t.pixels) {  // createTextureFromPixels / setTexturePixels: the pixels themselves, no file to decode
            *w = t.pw;
            *h = t.ph;
            return t.pixels;
        }
        if (!t.framePx.empty()) {  // an animation: that frame's pixels, unless they went with its bitmap
            const auto& px = t.framePx[static_cast<size_t>(std::max(0, frame)) % t.framePx.size()];
            if (px) {
                *w = t.cw;
                *h = t.ch;
                return px;
            }
        } else if (t.cpu) {
            *w = t.cw;
            *h = t.ch;
            return t.cpu;
        }
        if (t.failed) return nullptr;
        path = t.path;
        game = t.game;
    }
    anim::Info info;
    Frames frames;
    if (!game.key && decodeAnimation(wic, path, &info, &frames)) {
        std::lock_guard<std::mutex> lock(g_texLock);
        Texture& t = g_textures[id];
        keepAnimation(t, info, std::move(frames));  // the pixels now stay (additive)
        *w = t.cw;
        *h = t.ch;
        auto px = t.framePx[static_cast<size_t>(std::max(0, frame)) % t.framePx.size()];  // kept even if evicted below
        evictTextures();
        return px;
    }
    std::vector<uint32_t> px;
    int cw = 0, ch = 0;
    const bool ok = decodePixels(wic, path, game, px, cw, ch);
    std::lock_guard<std::mutex> lock(g_texLock);
    Texture& t = g_textures[id];
    if (!ok) {
        vhLog("overlay: could not decode texture %d", id);
        t.failed = true;
        return nullptr;
    }
    t.cpu = std::make_shared<const std::vector<uint32_t>>(std::move(px));
    t.cw = *w = cw;
    t.ch = *h = ch;
    auto cpu = t.cpu;  // kept by the caller even if evicted below
    evictTextures();
    return cpu;
}

// ---- preloadTextures' worker ------------------------------------------------------------------
// One thread, started by the first preload with work and stopped (joined) on a plugin reload, with at most kDecodedMax
// textures queued. A Win32 thread, not a std::thread: one still running at process exit is ended by Windows with the
// others, and no destructor of ours waits on it or terminates the process.
std::condition_variable g_preloadCv;  // with g_texLock
std::deque<int> g_preloadQueue;       // under g_texLock
HANDLE g_preloadThread;               // under g_texLock
bool g_preloadStop;                   // under g_texLock

DWORD WINAPI preloadThread(void*) {
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        wic = nullptr;
    std::unique_lock<std::mutex> lock(g_texLock);
    for (;;) {
        g_preloadCv.wait(lock, [] { return g_preloadStop || !g_preloadQueue.empty(); });
        if (g_preloadStop) break;
        const int id = g_preloadQueue.front();
        g_preloadQueue.pop_front();
        const std::wstring path = g_textures[id].path;
        const auto game = g_textures[id].game;
        lock.unlock();
        std::vector<uint32_t> px;
        int w = 0, h = 0;
        anim::Info info;
        Frames frames;
        const bool moving = !game.key && decodeAnimation(wic, path, &info, &frames);
        const bool ok = moving || decodePixels(wic, path, game, px, w, h);
        lock.lock();
        Texture& t = g_textures[id];
        t.loading = false;
        if (!ok) {
            vhLog("overlay: could not decode texture %d", id);
            t.failed = true;
        } else if (!t.drop && !t.bitmap && !t.cpu) {  // released meanwhile, or drawn first: the result is not wanted
            if (moving) {
                keepAnimation(t, info, std::move(frames));
            } else {
                t.cpu = std::make_shared<const std::vector<uint32_t>>(std::move(px));
                t.cw = w;
                t.ch = h;
                if (!t.info) t.info = stillInfo(w, h);
            }
        }
    }
    for (int id : g_preloadQueue) g_textures[id].loading = false;
    g_preloadQueue.clear();
    lock.unlock();
    if (wic) wic->Release();
    if (com) CoUninitialize();
    return 0;
}

// Overlay thread, at the top of each pass: frees what releaseTexture let go, and what preloads put past kDecodedMax.
// soft: the software path's own copies, or null.
struct Soft;
void dropSoftImage(Soft* soft, int id);
void tendTextures(Soft* soft) {
    std::lock_guard<std::mutex> lock(g_texLock);
    for (size_t id = 0; id < g_textures.size(); ++id) {
        Texture& t = g_textures[id];
        if (!t.drop || t.loading) continue;  // a preload still running sees drop and throws its result away
        freeDecoded(t);
        t.failed = t.additive = t.drop = false;
        dropSoftImage(soft, static_cast<int>(id));
    }
    evictTextures();
}

// drawTextFont's fonts; 0 is drawText's. Any other number draws as 0. The GDI
// names are for the software path, which has no stretch: the condensed Bahnschrifts by their GDI family names (a name
// a system lacks, as Wine may, falls back to its default font).
struct FontFace {
    const wchar_t* family;
    DWRITE_FONT_WEIGHT weight;
    DWRITE_FONT_STRETCH stretch;
    const wchar_t* gdiFamily;
    int gdiWeight;
};
constexpr FontFace kFonts[] = {
    {L"Segoe UI", DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_NORMAL, L"Segoe UI", FW_SEMIBOLD},
    {L"Impact", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, L"Impact", FW_NORMAL},
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STRETCH_CONDENSED, L"Bahnschrift Condensed", FW_BOLD},
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_SEMI_CONDENSED,
     L"Bahnschrift SemiBold SemiConden", FW_SEMIBOLD},
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_NORMAL, L"Bahnschrift Light", FW_LIGHT},
    {L"Georgia", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, L"Georgia", FW_NORMAL},
};
constexpr int kFontCount = static_cast<int>(std::size(kFonts));

// ---- Fonts made by plugins (createFont, after 0.14.2) ------------------------------------------------------------------
// A font file is read by DirectWrite through a collection of that one file (a collection loader whose key is its path;
// works on every Windows DirectWrite runs on, and Wine), and added for GDI with AddFontResourceEx(FR_PRIVATE), this
// process only, for the software path. An installed family is asked for by its name. Numbers from kOwnFontBase, never
// reused: a font stays made until the process ends.
constexpr int kOwnFontBase = 64, kOwnFontMax = 64;
struct OwnFont {
    std::wstring key;        // what it was made from (a full path or a family, lowercase), its weight and italic
    std::wstring file;       // the font file; empty for an installed family
    std::wstring family;     // DirectWrite's family: in the file's own collection, or installed
    std::wstring gdiFamily;  // GDI's (the software path); empty when GDI can't have it
    int weight = 400;
    bool italic = false;
    int stretch = DWRITE_FONT_STRETCH_NORMAL;  // a name GDI knows and DirectWrite doesn't ("Arial Narrow")
    std::vector<std::pair<IDWriteFactory*, IDWriteFontCollection*>> collections;  // a file's, one per factory
};
std::mutex g_fontLock;
std::vector<OwnFont> g_ownFonts;
std::vector<IDWriteFactory*> g_loaderOn;  // factories the loader below is registered with

// drawTextFont's fonts: kFonts, and createFont's.
bool fontKnown(int font) {
    if (font >= 0 && font < kFontCount) return true;
    if (font < kOwnFontBase || font >= kOwnFontBase + kOwnFontMax) return false;
    std::lock_guard<std::mutex> lock(g_fontLock);
    return font - kOwnFontBase < static_cast<int>(g_ownFonts.size());
}

// One font file, as DirectWrite enumerates a collection's files.
class OneFile final : public IDWriteFontFileEnumerator {
public:
    OneFile(IDWriteFactory* dw, std::wstring path) : dw_(dw), path_(std::move(path)) { dw_->AddRef(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteFontFileEnumerator)) {
            *out = static_cast<IDWriteFontFileEnumerator*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE MoveNext(BOOL* has) override {
        *has = FALSE;
        if (done_) return S_OK;
        done_ = true;
        const HRESULT hr = dw_->CreateFontFileReference(path_.c_str(), nullptr, &file_);
        if (SUCCEEDED(hr)) *has = TRUE;
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentFontFile(IDWriteFontFile** out) override {
        *out = file_;
        if (!file_) return E_FAIL;
        file_->AddRef();
        return S_OK;
    }

private:
    ~OneFile() {
        if (file_) file_->Release();
        dw_->Release();
    }
    LONG refs_ = 1;
    IDWriteFactory* dw_;
    std::wstring path_;
    IDWriteFontFile* file_ = nullptr;
    bool done_ = false;
};

// The collection loader: its key is a font file's path (wide characters, no terminating 0). Lives as long as the
// process, so it counts no references.
class OneFileLoader final : public IDWriteFontCollectionLoader {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteFontCollectionLoader)) {
            *out = static_cast<IDWriteFontCollectionLoader*>(this);
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateEnumeratorFromKey(IDWriteFactory* dw, const void* key, UINT32 size,
                                                      IDWriteFontFileEnumerator** out) override {
        *out = nullptr;
        if (!dw || !key || !size || size % sizeof(wchar_t)) return E_INVALIDARG;
        *out = new (std::nothrow) OneFile(dw, std::wstring(static_cast<const wchar_t*>(key), size / sizeof(wchar_t)));
        return *out ? S_OK : E_OUTOFMEMORY;
    }
};
OneFileLoader g_oneFileLoader;

// A font file's collection for this factory, made the first time it is asked for. Under g_fontLock. Null if
// DirectWrite can't read the file.
IDWriteFontCollection* collectionFor(IDWriteFactory* dw, OwnFont& f) {
    if (!dw || f.file.empty()) return nullptr;
    for (auto& c : f.collections)
        if (c.first == dw) return c.second;
    if (std::find(g_loaderOn.begin(), g_loaderOn.end(), dw) == g_loaderOn.end()) {
        const HRESULT hr = dw->RegisterFontCollectionLoader(&g_oneFileLoader);
        if (FAILED(hr) && hr != DWRITE_E_ALREADYREGISTERED) return nullptr;
        g_loaderOn.push_back(dw);
    }
    IDWriteFontCollection* coll = nullptr;
    if (FAILED(dw->CreateCustomFontCollection(&g_oneFileLoader, f.file.data(),
                                              static_cast<UINT32>(f.file.size() * sizeof(wchar_t)), &coll)) ||
        !coll || coll->GetFontFamilyCount() == 0) {
        if (coll) coll->Release();
        coll = nullptr;
    }
    f.collections.push_back({dw, coll});  // a failure is kept too: not tried again for this factory
    return coll;
}

// A family's name from DirectWrite: US English, else its first.
std::wstring familyName(IDWriteFontFamily* fam) {
    IDWriteLocalizedStrings* names = nullptr;
    std::wstring out;
    if (fam && SUCCEEDED(fam->GetFamilyNames(&names))) {
        UINT32 i = 0, len = 0;
        BOOL found = FALSE;
        if (FAILED(names->FindLocaleName(L"en-us", &i, &found)) || !found) i = 0;
        if (SUCCEEDED(names->GetStringLength(i, &len))) {
            out.resize(len + 1);
            if (FAILED(names->GetString(i, out.data(), len + 1))) out.clear();
            else out.resize(len);
        }
        names->Release();
    }
    return out;
}

IDWriteFactory* sharedDWrite() {
    static IDWriteFactory* dw = [] {
        IDWriteFactory* f = nullptr;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&f))))
            f = nullptr;
        return f;
    }();
    return dw;
}

// What drawing a createFont number takes: its family, collection (null: installed fonts), weight and italic. False for
// a number not made, or a file DirectWrite can't read: then drawText's font is used.
bool ownFontFace(IDWriteFactory* dw, int font, std::wstring* family, IDWriteFontCollection** coll, int* weight,
                 bool* italic, int* stretch) {
    std::lock_guard<std::mutex> lock(g_fontLock);
    const int i = font - kOwnFontBase;
    if (i < 0 || i >= static_cast<int>(g_ownFonts.size())) return false;
    OwnFont& f = g_ownFonts[i];
    *coll = f.file.empty() ? nullptr : collectionFor(dw, f);
    if (!f.file.empty() && !*coll) return false;
    *family = f.family;
    *weight = f.weight;
    *italic = f.italic;
    *stretch = f.stretch;
    return !family->empty();
}

// GDI's name for a createFont number (software path), with its weight and italic. False: drawText's font.
bool ownFontGdi(int font, std::wstring* family, int* weight, bool* italic) {
    std::lock_guard<std::mutex> lock(g_fontLock);
    const int i = font - kOwnFontBase;
    if (i < 0 || i >= static_cast<int>(g_ownFonts.size()) || g_ownFonts[i].gdiFamily.empty()) return false;
    *family = g_ownFonts[i].gdiFamily;
    *weight = g_ownFonts[i].weight;
    *italic = g_ownFonts[i].italic;
    return true;
}

// A text's height in pixels in a window H pixels high, and the format it is laid out with (null if DirectWrite
// refuses): one place for painting and getTextWidth.
float textPx(float size, int h) { return std::max(6.f, size * h); }
IDWriteTextFormat* textFormat(IDWriteFactory* dw, float px, int font = 0) {
    IDWriteTextFormat* fmt = nullptr;
    if (font >= kOwnFontBase) {
        std::wstring family;
        IDWriteFontCollection* coll = nullptr;
        int weight = 400, stretch = DWRITE_FONT_STRETCH_NORMAL;
        bool italic = false;
        if (ownFontFace(dw, font, &family, &coll, &weight, &italic, &stretch) &&
            SUCCEEDED(dw->CreateTextFormat(family.c_str(), coll, static_cast<DWRITE_FONT_WEIGHT>(weight),
                                           italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                           static_cast<DWRITE_FONT_STRETCH>(stretch), px, userLocale(), &fmt))) {
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            return fmt;
        }
        font = 0;
    }
    const FontFace& f = kFonts[font >= 0 && font < kFontCount ? font : 0];
    if (FAILED(dw->CreateTextFormat(f.family, nullptr, f.weight, DWRITE_FONT_STYLE_NORMAL, f.stretch, px, userLocale(),
                                    &fmt)))
        return nullptr;
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return fmt;
}

// ---- Text ------------------------------------------------------------------------------------
// Text is drawn through layouts kept between repaints: DrawText built one (and a text format) for every text on every
// repaint, about 60 a repaint with a menu open, in a handful of sizes. textFormat (above) stays for getTextWidth. A layout's box is the one DrawText was given
// (the window's width, twice the size high, aligned the same), so the picture is the same; and a layout knows where its
// ink goes, which the changed-area repaints below need.

struct Format {
    uint32_t px;  // the size's bits: the exact size, as before
    int align;
    int font;
    IDWriteTextFormat* format;
};
std::vector<Format> g_formats;  // a handful of sizes: a short list beats a map

IDWriteTextFormat* cachedFormat(IDWriteFactory* dw, float px, int align, int font) {
    uint32_t bits;
    memcpy(&bits, &px, sizeof bits);
    for (const Format& f : g_formats)
        if (f.px == bits && f.align == align && f.font == font) return f.format;
    IDWriteTextFormat* fmt = textFormat(dw, px, font);
    if (!fmt) return nullptr;
    fmt->SetTextAlignment(align == 1   ? DWRITE_TEXT_ALIGNMENT_CENTER
                          : align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                       : DWRITE_TEXT_ALIGNMENT_LEADING);
    if (g_formats.size() >= 64) {  // sizes that keep changing (a resize, a zoom): start over (layouts keep their own copy)
        for (Format& f : g_formats) f.format->Release();
        g_formats.clear();
    }
    g_formats.push_back({bits, align, font, fmt});
    return fmt;
}

struct Laid {
    uint32_t px;
    int align;
    int font;
    int boxW;  // the window's width it was laid out for
    IDWriteTextLayout* layout;
    float inkL, inkT, inkR, inkB;  // where its ink can go, from the box's corner
    uint64_t used;                 // the repaint it was last asked for in
};
std::unordered_map<std::wstring, std::vector<Laid>> g_layouts;  // by text: looked up without copying it
size_t g_laidCount = 0;
uint64_t g_paintNo = 0;  // counts repaints, for dropping layouts no longer drawn

// A text item's layout and its box's corner, or null (nothing to draw).
const Laid* textLayout(IDWriteFactory* dw, const Item& it, int w, int h, float* ox, float* oy) {
    if (it.str.empty()) return nullptr;
    const float px = textPx(it.h, h), span = static_cast<float>(w);
    const bool fromRight = it.align == 1 || it.align == 2;  // any other value draws as left-aligned, as it always did
    *ox = fromRight ? it.x * w - span : it.x * w;
    *oy = it.y * h;
    uint32_t bits;
    memcpy(&bits, &px, sizeof bits);
    auto found = g_layouts.find(it.str);
    if (found != g_layouts.end())
        for (Laid& l : found->second)
            if (l.px == bits && l.align == it.align && l.font == it.font && l.boxW == w) {
                l.used = g_paintNo;
                return &l;
            }
    IDWriteTextFormat* fmt = cachedFormat(dw, px, it.align, it.font);
    if (!fmt) return nullptr;
    const float boxW = it.align == 1 ? span * 2 : span, boxH = px * 2;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dw->CreateTextLayout(it.str.c_str(), static_cast<UINT32>(it.str.size()), fmt, boxW, boxH, &layout)))
        return nullptr;
    // If DirectWrite can't say: generous.
    Laid l{bits, it.align, it.font, w, layout, -px, -px, boxW + px, boxH + px, g_paintNo};
    DWRITE_OVERHANG_METRICS o{};
    if (SUCCEEDED(layout->GetOverhangMetrics(&o))) {
        // How far the ink reaches past each side of the box (negative: stops short of it). Antialiasing and hinting
        // can add a pixel or so past the outlines: 2 px, and a little more for large text.
        const float pad = 2.f + px * 0.05f;
        l.inkL = -o.left - pad;
        l.inkT = -o.top - pad;
        l.inkR = boxW + o.right + pad;
        l.inkB = boxH + o.bottom + pad;
    }
    std::vector<Laid>& v = found != g_layouts.end() ? found->second : g_layouts[it.str];
    v.push_back(l);
    ++g_laidCount;
    return &v.back();
}

// After a repaint: layouts not drawn for a while go, once there are many (ESP labels, coordinates that keep changing).
void dropOldLayouts() {
    if (g_laidCount <= 1500) return;
    const uint64_t keepFrom = g_paintNo > 8 ? g_paintNo - 8 : 0;
    for (auto it = g_layouts.begin(); it != g_layouts.end();) {
        auto& v = it->second;
        for (size_t i = 0; i < v.size();) {
            if (v[i].used < keepFrom || g_laidCount > 6000) {
                v[i].layout->Release();
                v[i] = v.back();
                v.pop_back();
                --g_laidCount;
            } else {
                ++i;
            }
        }
        it = v.empty() ? g_layouts.erase(it) : std::next(it);
    }
}

// ---- Painting ---------------------------------------------------------------------------------------

// A line's width in pixels on a picture H pixels high: never thinner than half a pixel (a width of 0 is a hairline).
float lineWidthPx(const Item& it, int h) { return std::max(0.5f, it.w * h); }

// Where an item can put pixels on a w x h picture (a pixel's padding for antialiasing); empty when it draws nothing.
dirty::Box itemBox(ID2D1RenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, const Item& it, int w, int h) {
    if (it.kind == TEXT_) {
        float ox, oy;
        const Laid* l = textLayout(dw, it, w, h, &ox, &oy);
        if (!l) return {};
        return {ox + l->inkL, oy + l->inkT, ox + l->inkR, oy + l->inkB};
    }
    // A mask, or a refused beginMask's marker, and its endMask: the whole window, whatever the grid. So they meet every
    // repainted area, paintArea always sees each pair (its layers stay balanced, and a mask stays open over the items
    // it covers), and a grid that changes repaints everything. A tighter box would break the partial repaint.
    if (it.kind == MASK_ON_ || it.kind == MASK_OFF_ || it.kind == CLIP_ON_ || it.kind == CLIP_OFF_)
        return {0, 0, static_cast<float>(w), static_cast<float>(h)};  // a clip as a mask: each pair is always seen
    if (it.kind == POLY_ || it.kind == LINE_) {
        if (it.pts.size() < 4) return {};
        dirty::Box b{it.pts[0] * w, it.pts[1] * h, it.pts[0] * w, it.pts[1] * h};
        for (size_t i = 2; i + 1 < it.pts.size(); i += 2) {
            b.l = std::min(b.l, it.pts[i] * w);
            b.r = std::max(b.r, it.pts[i] * w);
            b.t = std::min(b.t, it.pts[i + 1] * h);
            b.b = std::max(b.b, it.pts[i + 1] * h);
        }
        const float pad = it.kind == LINE_ ? lineWidthPx(it, h) / 2 + 1 : 1;
        if (it.kind == POLY_ && !(b.r > b.l && b.b > b.t)) return {};  // no area: nothing drawn
        return {b.l - pad, b.t - pad, b.r + pad, b.b + pad};
    }
    float x = it.x * w, y = it.y * h, bw = it.w * w, bh = it.h * h;
    // Its rectangle as given: drawImageAdd takes only w and h over 0.
    if (it.kind == ADD_) return {x - 1, y - 1, x + bw + 1, y + bh + 1};
    if (it.kind == IMAGE_) {
        ID2D1Bitmap* bmp = texture(rt, wic, it.align);
        if (!bmp) return {};
        const D2D1_SIZE_F sz = bmp->GetSize();
        const float sw = it.pts.size() == 4 ? it.pts[2] : sz.width, sh = it.pts.size() == 4 ? it.pts[3] : sz.height;
        if (!(it.h > 0)) bh = sw > 0 ? bw * sh / sw : 0;  // as drawItem decides it
    }
    // RECT_ and IMAGE_. A negative width or height draws (Direct2D takes the corners as given): box it the right way
    // round.
    const float l = std::min(x, x + bw), r = std::max(x, x + bw), t = std::min(y, y + bh), b = std::max(y, y + bh);
    if (!(r > l && b > t)) return {};
    return {l - 1, t - 1, r + 1, b + 1};
}

// RECT_, TEXT_, IMAGE_, POLY_ and LINE_; masks and additive images are paintArea's.
// drawGradient with Direct2D: a two-stop linear brush, top to bottom or left to right, over a rounded rectangle, filled
// or (a line width over 0) its outline, drawn inside the rectangle as the software path draws it.
void drawGradientItem(ID2D1RenderTarget* rt, const Item& it, int w, int h) {
    const float x0 = it.x * w, y0 = it.y * h, x1 = (it.x + it.w) * w, y1 = (it.y + it.h) * h;
    const float r = std::min(it.pts[0] * h, std::min(x1 - x0, y1 - y0) / 2), lw = it.pts[1] * h;
    const D2D1_GRADIENT_STOP stops[2] = {{0.f, colour(it.rgba)}, {1.f, colour(static_cast<uint32_t>(it.align))}};
    ID2D1GradientStopCollection* coll = nullptr;
    ID2D1LinearGradientBrush* g = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &coll))) {
        const D2D1_POINT_2F a = D2D1::Point2F(x0, y0), b = it.font ? D2D1::Point2F(x1, y0) : D2D1::Point2F(x0, y1);
        rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(a, b), coll, &g);
    }
    if (g) {
        if (lw > 0) {
            const float in = std::min(lw, std::min(x1 - x0, y1 - y0) / 2) / 2;
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0 + in, y0 + in, x1 - in, y1 - in),
                                                       std::max(0.f, r - in), std::max(0.f, r - in)),
                                     g, in * 2);
        } else {
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x0, y0, x1, y1), r, r), g);
        }
        g->Release();
    }
    if (coll) coll->Release();
}

void drawItem(ID2D1RenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, ID2D1SolidColorBrush* brush,
              const Item& it, int w, int h) {
    if (it.kind == IMAGE_) {
        ID2D1Bitmap* bmp = frameBitmap(rt, wic, it.align, it.font);
        if (!bmp) return;
        D2D1_SIZE_F sz = bmp->GetSize();
        const bool part = it.pts.size() == 4;  // drawImagePart: the source rectangle, the picture's pixels
        const float sw = part ? it.pts[2] : sz.width, sh = part ? it.pts[3] : sz.height;
        float x = it.x * w, y = it.y * h, bw = it.w * w;
        float bh = it.h > 0 ? it.h * h : sw > 0 ? bw * sh / sw : 0;
        const D2D1_RECT_F src = part ? D2D1::RectF(it.pts[0], it.pts[1], it.pts[0] + sw, it.pts[1] + sh) : D2D1::RectF(0, 0, sz.width, sz.height);
        rt->DrawBitmap(bmp, D2D1::RectF(x, y, x + bw, y + bh), (it.rgba & 0xFF) / 255.f,
                       D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, &src);
        return;
    }
    if (it.kind == GRAD_) {
        drawGradientItem(rt, it, w, h);
        return;
    }
    brush->SetColor(colour(it.rgba));
    if (it.kind == RECT_) {
        rt->FillRectangle(D2D1::RectF(it.x * w, it.y * h, (it.x + it.w) * w, (it.y + it.h) * h), brush);
        return;
    }
    if (it.kind == LINE_) {
        if (it.pts.size() != 4) return;
        rt->DrawLine(D2D1::Point2F(it.pts[0] * w, it.pts[1] * h), D2D1::Point2F(it.pts[2] * w, it.pts[3] * h), brush,
                     lineWidthPx(it, h));  // flat ends, Direct2D's default
        return;
    }
    if (it.kind == POLY_) {
        if (it.pts.size() < 6) return;
        // Filled even-odd (Direct2D's ALTERNATE).
        ID2D1Factory* f = nullptr;
        ID2D1PathGeometry* path = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        rt->GetFactory(&f);
        if (f && SUCCEEDED(f->CreatePathGeometry(&path)) && SUCCEEDED(path->Open(&sink))) {
            sink->BeginFigure(D2D1::Point2F(it.pts[0] * w, it.pts[1] * h), D2D1_FIGURE_BEGIN_FILLED);
            for (size_t i = 2; i + 1 < it.pts.size(); i += 2)
                sink->AddLine(D2D1::Point2F(it.pts[i] * w, it.pts[i + 1] * h));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (SUCCEEDED(sink->Close())) rt->FillGeometry(path, brush);
        }
        if (sink) sink->Release();
        if (path) path->Release();
        if (f) f->Release();
        return;
    }
    if (it.kind != TEXT_) return;
    float ox, oy;
    if (const Laid* l = textLayout(dw, it, w, h, &ox, &oy)) rt->DrawTextLayout(D2D1::Point2F(ox, oy), l->layout, brush);
}

// A mask's grid at window pixel (px, py), 0..255: the grid stretched over the w x h window, bilinear and clamped at
// its edges, sampled at the pixel's centre (as Direct2D's bitmap brush samples it).
uint32_t maskAt(const Item& m, int w, int h, int px, int py) {
    const int mw = m.align, mh = m.font;
    const float u = std::clamp((px + 0.5f) * mw / w - 0.5f, 0.f, mw - 1.f),
                v = std::clamp((py + 0.5f) * mh / h - 0.5f, 0.f, mh - 1.f);
    const int x0 = static_cast<int>(u), y0 = static_cast<int>(v);
    const int x1 = std::min(x0 + 1, mw - 1), y1 = std::min(y0 + 1, mh - 1);
    const float fx = u - x0, fy = v - y0;
    const uint8_t* g = m.mask.data();
    const float top = g[y0 * mw + x0] + (g[y0 * mw + x1] - g[y0 * mw + x0]) * fx,
                bot = g[y1 * mw + x0] + (g[y1 * mw + x1] - g[y1 * mw + x0]) * fx;
    return static_cast<uint32_t>(top + (bot - top) * fy + 0.5f);
}

// drawImageAdd on the CPU, onto a top-down premultiplied BGRA picture whose pixel (0,0) is window pixel (ox, oy):
// the image's pixels (sw x sh), stretched bilinear over the window rectangle x0,y0 to x1,y1, times the tint's colour
// and strength (0xRRGGBBSS, 128 = as is), are added to what is there, capped at 255; alpha becomes the largest of the
// old alpha and the new colour. Only window pixels inside `clip` are written (the area being repainted).
void addImage(uint32_t* dst, int stride, int ox, int oy, const RECT& clip, const uint32_t* src, int sw, int sh,
              float x0, float y0, float x1, float y1, uint32_t tint) {
    if (!(x1 > x0 && y1 > y0) || sw <= 0 || sh <= 0) return;
    const float k = (tint & 0xFF) / 128.f;
    const float mr = ((tint >> 24) & 0xFF) / 255.f * k, mg = ((tint >> 16) & 0xFF) / 255.f * k,
                mb = ((tint >> 8) & 0xFF) / 255.f * k;
    // The pixels whose centres are inside the rectangle, within clip.
    const int l = std::max<int>(clip.left, static_cast<int>(std::ceil(x0 - 0.5f))),
              r = std::min<int>(clip.right, static_cast<int>(std::ceil(x1 - 0.5f))),
              t = std::max<int>(clip.top, static_cast<int>(std::ceil(y0 - 0.5f))),
              b = std::min<int>(clip.bottom, static_cast<int>(std::ceil(y1 - 0.5f)));
    for (int y = t; y < b; ++y) {
        const float v = std::clamp((y + 0.5f - y0) / (y1 - y0) * sh - 0.5f, 0.f, sh - 1.f);
        const int v0 = static_cast<int>(v), v1 = std::min(v0 + 1, sh - 1);
        const float fy = v - v0;
        uint32_t* row = dst + static_cast<size_t>(y - oy) * stride;
        for (int x = l; x < r; ++x) {
            const float u = std::clamp((x + 0.5f - x0) / (x1 - x0) * sw - 0.5f, 0.f, sw - 1.f);
            const int u0 = static_cast<int>(u), u1 = std::min(u0 + 1, sw - 1);
            const float fx = u - u0;
            const uint32_t a = src[v0 * sw + u0], bq = src[v0 * sw + u1], c = src[v1 * sw + u0], d = src[v1 * sw + u1];
            auto at = [&](int shift) {
                const float top = ((a >> shift) & 0xFF) + (((bq >> shift) & 0xFF) - float((a >> shift) & 0xFF)) * fx,
                            bot = ((c >> shift) & 0xFF) + (((d >> shift) & 0xFF) - float((c >> shift) & 0xFF)) * fx;
                return top + (bot - top) * fy;
            };
            uint32_t& p = row[x - ox];
            const uint32_t nb = std::min(255u, (p & 0xFF) + static_cast<uint32_t>(at(0) * mb + 0.5f)),
                           ng = std::min(255u, ((p >> 8) & 0xFF) + static_cast<uint32_t>(at(8) * mg + 0.5f)),
                           nr = std::min(255u, ((p >> 16) & 0xFF) + static_cast<uint32_t>(at(16) * mr + 0.5f)),
                           na = std::max({p >> 24, nr, ng, nb});
            p = (na << 24) | (nr << 16) | (ng << 8) | nb;
        }
    }
}

// Opens a mask: a layer whose opacity is the grid, stretched over the window. Its brush is placed in window pixels
// under paintArea's translation, so the grid lines up whatever part is repainted. False if Direct2D refused.
struct MaskLayer {
    ID2D1Layer* layer = nullptr;
    ID2D1BitmapBrush* brush = nullptr;  // both released once the layer is popped
};
bool pushMask(ID2D1RenderTarget* rt, const Item& m, int w, int h, MaskLayer* out) {
    const int mw = m.align, mh = m.font;
    std::vector<uint32_t> px(m.mask.size());
    for (size_t i = 0; i < px.size(); ++i) px[i] = m.mask[i] * 0x01010101u;  // premultiplied white, alpha the grid
    ID2D1Bitmap* bmp = nullptr;
    const auto props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    if (FAILED(rt->CreateBitmap(D2D1::SizeU(mw, mh), px.data(), mw * 4, props, &bmp))) return false;
    const bool ok =
        SUCCEEDED(rt->CreateBitmapBrush(bmp, D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                                                         D2D1_BITMAP_INTERPOLATION_MODE_LINEAR),
                                        &out->brush)) &&
        SUCCEEDED(rt->CreateLayer(nullptr, &out->layer));
    bmp->Release();
    if (!ok) {
        if (out->brush) out->brush->Release();
        *out = {};
        return false;
    }
    out->brush->SetTransform(D2D1::Matrix3x2F::Scale(static_cast<float>(w) / mw, static_cast<float>(h) / mh));
    rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                        D2D1::IdentityMatrix(), 1.f, out->brush),
                  out->layer);
    return true;
}

int g_addRounds = 0;  // drawImageAdd's EndDraw/BeginDraw round trips (overlaytest counts them)

// Paints the part `area` of a w x h picture (between BeginDraw and EndDraw). The target is that part alone (its
// corner is the picture's area.l, area.t): it is cleared, and every item whose box meets it is drawn, in order.
// `boxes`: each item's itemBox, or null to draw them all. `bits`: the w x h window picture the target is bound to (a
// DIB, `stride` pixels a row), which drawImageAdd adds into on the CPU; null where there is none (a WIC target), and
// additive images are not drawn. Returns the first failure of the drawing it ended and began again for them.
HRESULT paintArea(ID2D1RenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, const std::vector<Item>& items,
                  const std::vector<dirty::Box>* boxes, int w, int h, const dirty::Box& area, uint32_t* bits = nullptr,
                  int stride = 0) {
    ++g_paintNo;
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));  // the whole target, whatever the transform
    ID2D1SolidColorBrush* brush = nullptr;
    rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &brush);
    if (!brush) return S_OK;
    HRESULT result = S_OK;
    rt->SetTransform(D2D1::Matrix3x2F::Translation(-area.l, -area.t));
    // One stack for masks and clips, as Direct2D pops them in reverse order: an endMask or clipEnd first closes what
    // was opened inside it and is still open. A refused beginMask's marker has no layer.
    struct Open {
        bool clip;
        MaskLayer m;
    };
    std::vector<Open> masks;
    int open = 0;  // the masks with a layer, and the clips
    auto pop = [&] {
        Open o = masks.back();
        masks.pop_back();
        if (o.clip) {
            rt->PopAxisAlignedClip();
            --open;
            return;
        }
        if (!o.m.layer) return;
        rt->PopLayer();
        o.m.layer->Release();
        o.m.brush->Release();
        --open;
    };
    auto close = [&](bool clip) {  // the innermost open one of that kind, and anything opened inside it
        auto it = std::find_if(masks.rbegin(), masks.rend(), [clip](const Open& o) { return o.clip == clip; });
        if (it == masks.rend()) return;  // an end without its begin does nothing
        for (size_t n = static_cast<size_t>(it - masks.rbegin()) + 1; n; --n) pop();
    };
    for (size_t i = 0; i < items.size(); ++i) {
        if (boxes && !dirty::meets((*boxes)[i], area)) continue;
        const Item& it = items[i];
        if (it.kind == MASK_ON_) {
            MaskLayer m;
            if (!it.mask.empty() && pushMask(rt, it, w, h, &m)) ++open;
            masks.push_back({false, m});
        } else if (it.kind == MASK_OFF_) {
            close(false);
        } else if (it.kind == CLIP_ON_) {
            rt->PushAxisAlignedClip(D2D1::RectF(it.x * w, it.y * h, (it.x + it.w) * w, (it.y + it.h) * h),
                                    D2D1_ANTIALIAS_MODE_ALIASED);  // whole pixels, as the software path clips
            masks.push_back({true, {}});
            ++open;
        } else if (it.kind == CLIP_OFF_) {
            close(true);
        } else if (it.kind == ADD_) {
            // Direct2D has no blend for it: end drawing, add into the window's picture (only the repainted area, which
            // the target is bound to), and begin again. The DC target takes up the picture as it is at BeginDraw. Not
            // inside a mask (a layer can't stay open over EndDraw). A run of them
            // (items outside the area between them don't count) is added under one EndDraw and BeginDraw: each copies
            // the whole area between the DIB and the target.
            if (!bits || open) continue;
            const RECT clip{std::max(0L, static_cast<LONG>(area.l)), std::max(0L, static_cast<LONG>(area.t)),
                            std::min<LONG>(w, static_cast<LONG>(area.r)), std::min<LONG>(h, static_cast<LONG>(area.b))};
            bool ended = false;
            for (size_t j = i; j < items.size(); ++j) {
                if (boxes && !dirty::meets((*boxes)[j], area)) continue;
                const Item& a = items[j];
                if (a.kind != ADD_) break;
                i = j;
                int iw = 0, ih = 0;
                const auto px = texturePixels(wic, a.align, &iw, &ih, a.font);
                if (!px) continue;
                if (!ended) {
                    ++g_addRounds;
                    const HRESULT hr = rt->EndDraw();
                    if (FAILED(hr) && SUCCEEDED(result)) result = hr;
                    GdiFlush();
                    ended = true;
                }
                addImage(bits, stride, 0, 0, clip, px->data(), iw, ih, a.x * w, a.y * h, (a.x + a.w) * w,
                         (a.y + a.h) * h, a.rgba);
            }
            if (ended) rt->BeginDraw();  // no Clear: the picture so far stays; the transform is kept
        } else {
            drawItem(rt, dw, wic, brush, it, w, h);
        }
    }
    while (!masks.empty()) pop();  // masks left open close here: EndDraw fails with a layer pushed
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    brush->Release();
    return result;
}

// Paints a whole draw list on a w x h target (between BeginDraw and EndDraw): overlaytest's renders.
[[maybe_unused]] void paint(ID2D1RenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic,
                            const std::vector<Item>& items, int w, int h) {
    g_texFrame++;
    paintArea(rt, dw, wic, items, nullptr, w, h, {0, 0, static_cast<float>(w), static_cast<float>(h)});
}

// ---- Software painting (no Direct2D DC render target) ---------------------
// The DIB is top-down 32-bit premultiplied BGRA, as UpdateLayeredWindow takes it.
struct Soft {
    uint32_t* px = nullptr;  // the DIB: the box being painted
    int w = 0, h = 0;        // its size
    int ox = 0, oy = 0;      // its top left in the window
    int fw = 0, fh = 0;      // the window's size (what the items' 0..1 coordinates are of)
    // Text: drawn white on black with GDI into a scratch DIB, whose brightness is the coverage.
    HDC dc = nullptr;
    HBITMAP scratch = nullptr;
    uint32_t* scratchPx = nullptr;
    int sw = 0, sh = 0;
    std::map<int, HFONT> fonts;  // by size and font
    // Images: decoded once to premultiplied BGRA, by texture id.
    struct Image {
        int w = 0, h = 0;
        std::vector<uint32_t> px;
        std::vector<std::shared_ptr<const std::vector<uint32_t>>> frames;  // an animated GIF's, as shown (px unused)
        bool failed = false;
        uint64_t used = 0;  // as Texture::used, and as few kept (kDecodedMax)
        uint32_t version = 0;  // Texture::version it was made from
        const uint32_t* pixels(int frame) const {
            return frames.empty() ? px.data() : frames[static_cast<size_t>(std::max(0, frame)) % frames.size()]->data();
        }
    };
    std::map<int, Image> images;
};

// Source over, src premultiplied (each 0..255).
inline void over(uint32_t& d, uint32_t sb, uint32_t sg, uint32_t sr, uint32_t sa) {
    const uint32_t ia = 255 - sa;
    const uint32_t db = d & 0xFF, dg = (d >> 8) & 0xFF, dr = (d >> 16) & 0xFF, da = d >> 24;
    d = ((sa + (da * ia + 127) / 255) << 24) | ((sr + (dr * ia + 127) / 255) << 16) |
        ((sg + (dg * ia + 127) / 255) << 8) | (sb + (db * ia + 127) / 255);
}

// rgba with its alpha scaled by cover (0..255), premultiplied, onto d.
inline void overColour(uint32_t& d, uint32_t rgba, uint32_t cover) {
    const uint32_t a = ((rgba & 0xFF) * cover + 127) / 255;
    if (!a) return;
    over(d, (((rgba >> 8) & 0xFF) * a + 127) / 255, (((rgba >> 16) & 0xFF) * a + 127) / 255,
         (((rgba >> 24) & 0xFF) * a + 127) / 255, a);
}

void softRect(Soft& s, const Item& it) {
    const int x0 = std::max(0, static_cast<int>(it.x * s.fw + 0.5f) - s.ox);
    const int y0 = std::max(0, static_cast<int>(it.y * s.fh + 0.5f) - s.oy);
    const int x1 = std::min(s.w, static_cast<int>((it.x + it.w) * s.fw + 0.5f) - s.ox);
    const int y1 = std::min(s.h, static_cast<int>((it.y + it.h) * s.fh + 0.5f) - s.oy);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) overColour(s.px[static_cast<size_t>(y) * s.w + x], it.rgba, 255);
}

HFONT softFont(Soft& s, int px, int font = 0) {
    const int key = px * (kOwnFontBase + kOwnFontMax) + font;
    auto f = s.fonts.find(key);
    if (f != s.fonts.end()) return f->second;
    std::wstring own;
    int weight = 400;
    bool italic = false;
    HFONT made = nullptr;
    if (font >= kOwnFontBase && ownFontGdi(font, &own, &weight, &italic))
        made = CreateFontW(-px, 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, own.c_str());
    if (!made) {
        const FontFace& face = kFonts[font >= 0 && font < kFontCount ? font : 0];
        made = CreateFontW(-px, 0, 0, 0, face.gdiWeight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face.gdiFamily);
    }
    s.fonts[key] = made;
    return made;
}

// A text item's box in window pixels: top left in *x, *y, size in *ext (2 px around the glyphs for their
// antialiasing). Leaves its font selected in s.dc. False for none.
bool softTextBox(Soft& s, const Item& it, int* x, int* y, SIZE* ext) {
    if (it.str.empty()) return false;
    const int px = static_cast<int>(textPx(it.h, s.fh) + 0.5f);
    SelectObject(s.dc, softFont(s, px, it.font));
    if (!GetTextExtentPoint32W(s.dc, it.str.c_str(), static_cast<int>(it.str.size()), ext)) return false;
    int x0 = static_cast<int>(it.x * s.fw + 0.5f) - 2;
    if (it.align == 1) x0 -= ext->cx / 2;
    else if (it.align == 2) x0 -= ext->cx;
    *x = x0;
    *y = static_cast<int>(it.y * s.fh + 0.5f) - 2;
    ext->cx = std::min(static_cast<int>(ext->cx) + 4, s.fw);
    ext->cy = std::min(static_cast<int>(ext->cy) + 4, s.fh);
    return ext->cx > 0 && ext->cy > 0;
}

// A text's width in pixels at SIZE in a window H pixels high, as the software path (GDI) or Direct2D's
// (DirectWrite) lays it out. Any thread: its own DC, fonts and factory, under a lock.
float textWidthPx(const std::wstring& str, float size, int h, bool soft, int font = 0) {
    static std::mutex lock;
    static Soft gdi;
    static IDWriteFactory* dw;
    if (str.empty()) return 0;
    std::lock_guard<std::mutex> hold(lock);
    if (soft) {
        if (!gdi.dc) gdi.dc = CreateCompatibleDC(nullptr);
        SIZE ext{};
        SelectObject(gdi.dc, softFont(gdi, static_cast<int>(textPx(size, h) + 0.5f), font));
        return GetTextExtentPoint32W(gdi.dc, str.c_str(), static_cast<int>(str.size()), &ext) ? static_cast<float>(ext.cx) : 0;
    }
    if (!dw && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                          reinterpret_cast<IUnknown**>(&dw))))
        return 0;
    IDWriteTextFormat* fmt = textFormat(dw, textPx(size, h), font);
    IDWriteTextLayout* layout = nullptr;
    DWRITE_TEXT_METRICS tm{};
    if (fmt && SUCCEEDED(dw->CreateTextLayout(str.c_str(), static_cast<UINT32>(str.size()), fmt, 1e6f, 1e6f, &layout))) {
        layout->GetMetrics(&tm);
        layout->Release();
    }
    if (fmt) fmt->Release();
    return tm.widthIncludingTrailingWhitespace;
}

void softText(Soft& s, const Item& it) {
    int tx, ty;
    SIZE ext{};
    if (!softTextBox(s, it, &tx, &ty, &ext)) return;
    const int tw = ext.cx, th = ext.cy;
    if (tw > s.sw || th > s.sh) {
        HBITMAP fresh = nullptr;
        const int nw = std::max(tw, s.sw), nh = std::max(th, s.sh);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), nw, -nh, 1, 32, BI_RGB};
        void* bits = nullptr;
        fresh = CreateDIBSection(s.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!fresh) return;
        SelectObject(s.dc, fresh);
        if (s.scratch) DeleteObject(s.scratch);
        s.scratch = fresh;
        s.scratchPx = static_cast<uint32_t*>(bits);
        s.sw = nw;
        s.sh = nh;
    }
    for (int y = 0; y < th; y++) std::fill_n(s.scratchPx + static_cast<size_t>(y) * s.sw, tw, 0u);
    SetBkMode(s.dc, TRANSPARENT);
    SetTextColor(s.dc, RGB(255, 255, 255));
    TextOutW(s.dc, 2, 2, it.str.c_str(), static_cast<int>(it.str.size()));
    GdiFlush();
    const int x0 = tx - s.ox, y0 = ty - s.oy;
    for (int y = 0; y < th; y++) {
        const int dy = y0 + y;
        if (dy < 0 || dy >= s.h) continue;
        const uint32_t* row = s.scratchPx + static_cast<size_t>(y) * s.sw;
        for (int x = 0; x < tw; x++) {
            const int dx = x0 + x;
            if (dx < 0 || dx >= s.w) continue;
            const uint32_t c = row[x];
            const uint32_t cover = std::max({c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF});
            if (cover) overColour(s.px[static_cast<size_t>(dy) * s.w + dx], it.rgba, cover);
        }
    }
}

Soft::Image* softImage(Soft& s, IWICImagingFactory* wic, int id) {
    auto found = s.images.find(id);
    if (found != s.images.end()) {
        uint32_t version = 0;
        {
            std::lock_guard<std::mutex> lock(g_texLock);
            if (id >= 0 && id < static_cast<int>(g_textures.size())) version = g_textures[id].version;
        }
        if (found->second.version == version) {
            found->second.used = g_texFrame;
            return found->second.failed ? nullptr : &found->second;
        }
        s.images.erase(found);  // new pixels (setTexturePixels)
    }
    while (s.images.size() >= kDecodedMax) {
        auto oldest = s.images.end();
        for (auto it = s.images.begin(); it != s.images.end(); ++it)
            if (it->second.used < g_texFrame && (oldest == s.images.end() || it->second.used < oldest->second.used))
                oldest = it;
        if (oldest == s.images.end()) break;  // all drawn this frame
        s.images.erase(oldest);
    }
    Soft::Image& img = s.images[id];
    img.used = g_texFrame;
    img.failed = true;
    std::wstring path;
    gamepic::Request game;
    std::shared_ptr<const std::vector<uint32_t>> cpu;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (id < 0 || id >= static_cast<int>(g_textures.size())) return nullptr;
        Texture& t = g_textures[id];
        path = t.path;
        img.version = t.version;
        if (const auto& p = t.pixels) {  // pixels given in memory (createTextureFromPixels)
            img.px = *p;
            img.w = t.pw;
            img.h = t.ph;
            img.failed = false;
            return &img;
        }
        game = t.game;
        cpu.swap(t.cpu);  // preloaded: taken over, so it isn't kept twice
        if (!t.bitmap) img.frames.swap(t.framePx);  // a preloaded animation's frames too (never Direct2D's)
        img.w = t.cw;
        img.h = t.ch;
    }
    anim::Info info;
    if (std::any_of(img.frames.begin(), img.frames.end(), [](const auto& f) { return !f; })) img.frames.clear();
    if (!img.frames.empty()) {  // a preloaded animation
        img.failed = false;
    } else if (cpu) {
        img.px = *cpu;
        img.failed = false;
    } else if (!game.key && decodeAnimation(wic, path, &info, &img.frames)) {
        img.w = info.w;
        img.h = info.h;
        img.failed = false;
        std::lock_guard<std::mutex> lock(g_texLock);
        Texture& t = g_textures[id];
        if (!t.info || t.info->frames() != info.frames()) t.info = std::make_shared<const anim::Info>(std::move(info));
        g_anyAnimation = true;
    } else {
        img.failed = !decodePixels(wic, path, game, img.px, img.w, img.h);
        if (img.failed && game.key) {
            std::lock_guard<std::mutex> lock(g_texLock);
            g_textures[id].failed = true;  // let ViceMenu fall back to the local image
        }
    }
    if (img.failed) {
        vhLog("overlay: could not decode texture %d", id);
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(g_texLock);
    if (!g_textures[id].info) g_textures[id].info = stillInfo(img.w, img.h);
    return &img;
}

void softImageItem(Soft& s, IWICImagingFactory* wic, const Item& it) {
    Soft::Image* img = softImage(s, wic, it.align);
    if (!img) return;
    // drawImagePart: only the source rectangle (the picture's pixels, kept inside it)
    const bool part = it.pts.size() == 4;
    const int sx = part ? std::clamp(static_cast<int>(it.pts[0]), 0, img->w - 1) : 0, sy = part ? std::clamp(static_cast<int>(it.pts[1]), 0, img->h - 1) : 0;
    const int sw = part ? std::clamp(static_cast<int>(it.pts[2] + 0.5f), 1, img->w - sx) : img->w;
    const int sh = part ? std::clamp(static_cast<int>(it.pts[3] + 0.5f), 1, img->h - sy) : img->h;
    const float bw = it.w * s.fw, bh = it.h > 0 ? it.h * s.fh : bw * sh / sw;
    const int x0 = static_cast<int>(it.x * s.fw + 0.5f) - s.ox, y0 = static_cast<int>(it.y * s.fh + 0.5f) - s.oy;
    const int iw = static_cast<int>(bw + 0.5f), ih = static_cast<int>(bh + 0.5f);
    const uint32_t opacity = it.rgba & 0xFF;
    const uint32_t* px = img->pixels(it.font);
    for (int y = std::max(0, -y0); y < ih && y0 + y < s.h; y++) {
        const uint32_t* srow = px + static_cast<size_t>(sy + std::min(sh - 1, y * sh / ih)) * img->w + sx;
        uint32_t* drow = s.px + static_cast<size_t>(y0 + y) * s.w;
        for (int x = std::max(0, -x0); x < iw && x0 + x < s.w; x++) {
            const uint32_t c = srow[std::min(sw - 1, x * sw / iw)];
            const uint32_t a = ((c >> 24) * opacity + 127) / 255;
            if (!a) continue;
            over(drow[x0 + x], ((c & 0xFF) * opacity + 127) / 255, (((c >> 8) & 0xFF) * opacity + 127) / 255,
                 (((c >> 16) & 0xFF) * opacity + 127) / 255, a);
        }
    }
}

void dropSoftImage(Soft* soft, int id) {
    if (soft) soft->images.erase(id);
}

// A polygon in window pixels (x,y pairs), filled even-odd where pixel centres are inside it, without antialiasing.
void softFill(Soft& s, const std::vector<float>& p, uint32_t rgba) {
    const size_t n = p.size() / 2;
    if (n < 3) return;
    std::vector<float> xs;
    for (int y = 0; y < s.h; y++) {
        const float cy = s.oy + y + 0.5f;
        xs.clear();
        for (size_t i = 0; i < n; i++) {
            const size_t j = (i + 1) % n;
            const float ya = p[2 * i + 1], yb = p[2 * j + 1];
            if ((ya <= cy) != (yb <= cy)) xs.push_back(p[2 * i] + (cy - ya) / (yb - ya) * (p[2 * j] - p[2 * i]));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            // The pixels whose centres lie between the two crossings.
            const int x0 = std::max(0, static_cast<int>(std::ceil(xs[k] - 0.5f)) - s.ox);
            const int x1 = std::min(s.w, static_cast<int>(std::ceil(xs[k + 1] - 0.5f)) - s.ox);
            for (int x = x0; x < x1; x++) overColour(s.px[static_cast<size_t>(y) * s.w + x], rgba, 255);
        }
    }
}

// A polygon or line item's outline in window pixels; a line is its four corners (flat ends). Empty: nothing drawn.
std::vector<float> softOutline(const Soft& s, const Item& it) {
    std::vector<float> p(it.pts.size());
    for (size_t i = 0; i + 1 < p.size(); i += 2) {
        p[i] = it.pts[i] * s.fw;
        p[i + 1] = it.pts[i + 1] * s.fh;
    }
    if (it.kind != LINE_) return p;
    const float dx = p[2] - p[0], dy = p[3] - p[1], len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0)) return {};
    // At least a pixel wide: softFill has no antialiasing, and a thinner quad can miss every pixel centre.
    const float k = std::max(1.f, lineWidthPx(it, s.fh)) / 2 / len, nx = -dy * k, ny = dx * k;
    return {p[0] + nx, p[1] + ny, p[2] + nx, p[3] + ny, p[2] - nx, p[3] - ny, p[0] - nx, p[1] - ny};
}

// The box (window pixels) around everything the list draws, inside the window. False: nothing shows.
bool softBounds(Soft& s, IWICImagingFactory* wic, const std::vector<Item>& items, RECT* box) {
    g_texFrame++;  // each software frame starts here, then softPaint
    LONG l = LONG_MAX, t = LONG_MAX, r = LONG_MIN, b = LONG_MIN;
    auto add = [&](float x0, float y0, float x1, float y1) {
        l = std::min(l, static_cast<LONG>(std::floor(x0)));
        t = std::min(t, static_cast<LONG>(std::floor(y0)));
        r = std::max(r, static_cast<LONG>(std::ceil(x1)) + 1);
        b = std::max(b, static_cast<LONG>(std::ceil(y1)) + 1);
    };
    for (auto& it : items) {
        if (it.kind == RECT_) {
            add(it.x * s.fw, it.y * s.fh, (it.x + it.w) * s.fw, (it.y + it.h) * s.fh);
        } else if (it.kind == TEXT_) {
            int x, y;
            SIZE ext{};
            if (softTextBox(s, it, &x, &y, &ext)) add(static_cast<float>(x), static_cast<float>(y),
                                                      static_cast<float>(x + ext.cx), static_cast<float>(y + ext.cy));
        } else if (it.kind == IMAGE_) {
            if (Soft::Image* img = softImage(s, wic, it.align)) {
                const float sw = it.pts.size() == 4 ? it.pts[2] : float(img->w), sh = it.pts.size() == 4 ? it.pts[3] : float(img->h);
                const float bw = it.w * s.fw, bh = it.h > 0 ? it.h * s.fh : bw * sh / sw;
                add(it.x * s.fw, it.y * s.fh, it.x * s.fw + bw, it.y * s.fh + bh);
            }
        } else if (it.kind == POLY_ || it.kind == LINE_) {
            const std::vector<float> p = softOutline(s, it);
            for (size_t i = 0; i + 1 < p.size(); i += 2) add(p[i], p[i + 1], p[i], p[i + 1]);
        } else if (it.kind == ADD_ || it.kind == GRAD_) {
            add(it.x * s.fw, it.y * s.fh, (it.x + it.w) * s.fw, (it.y + it.h) * s.fh);
        }
        // MASK_ON_, MASK_OFF_, CLIP_ON_ and CLIP_OFF_ draw nothing themselves: they only take away from what is inside.
    }
    l = std::max(l, 0L);
    t = std::max(t, 0L);
    r = std::min(r, static_cast<LONG>(s.fw));
    b = std::min(b, static_cast<LONG>(s.fh));
    if (l >= r || t >= b) return false;
    *box = {l, t, r, b};
    return true;
}

// drawGradient on the CPU: each pixel's cover from its distance to the rounded rectangle (and, for an outline, to the
// rectangle inside it by the line width), its colour the two colours mixed by where it is from the start edge.
void softGradient(Soft& s, const Item& it) {
    const float x0 = it.x * s.fw, y0 = it.y * s.fh, x1 = (it.x + it.w) * s.fw, y1 = (it.y + it.h) * s.fh;
    const float hw = (x1 - x0) / 2, hh = (y1 - y0) / 2, cx = x0 + hw, cy = y0 + hh;
    const float r = std::min(it.pts[0] * s.fh, std::min(hw, hh)), lw = std::min(it.pts[1] * s.fh, std::min(hw, hh));
    auto dist = [&](float px, float py, float in) {  // signed distance to the rounded rectangle shrunk by IN
        const float rr = std::max(0.f, r - in);
        const float qx = std::abs(px - cx) - (hw - in) + rr, qy = std::abs(py - cy) - (hh - in) + rr;
        return std::min(std::max(qx, qy), 0.f) + std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) - rr;
    };
    const uint32_t a = it.rgba, b = static_cast<uint32_t>(it.align);
    const int px0 = std::max(0, static_cast<int>(x0) - s.ox), py0 = std::max(0, static_cast<int>(y0) - s.oy);
    const int px1 = std::min(s.w, static_cast<int>(x1 + 1) - s.ox), py1 = std::min(s.h, static_cast<int>(y1 + 1) - s.oy);
    for (int y = py0; y < py1; y++)
        for (int x = px0; x < px1; x++) {
            const float fx = x + s.ox + 0.5f, fy = y + s.oy + 0.5f;
            float cover = std::clamp(0.5f - dist(fx, fy, 0), 0.f, 1.f);
            if (lw > 0) cover *= std::clamp(0.5f + dist(fx, fy, lw), 0.f, 1.f);
            if (cover <= 0) continue;
            const float t = std::clamp(it.font ? (fx - x0) / (x1 - x0) : (fy - y0) / (y1 - y0), 0.f, 1.f);
            auto mix = [&](int shift) {
                return static_cast<uint32_t>(((a >> shift) & 0xFF) + (((b >> shift) & 0xFF) - static_cast<float>((a >> shift) & 0xFF)) * t + 0.5f);
            };
            overColour(s.px[static_cast<size_t>(y) * s.w + x], mix(24) << 24 | mix(16) << 16 | mix(8) << 8 | mix(0),
                       static_cast<uint32_t>(cover * 255 + 0.5f));
        }
}

void softPaint(Soft& s, IWICImagingFactory* wic, const std::vector<Item>& items) {
    const size_t n = static_cast<size_t>(s.w) * s.h;
    std::fill_n(s.px, n, 0u);
    // A mask paints what is inside it onto a cleared picture, kept here with the picture from before it; its endMask
    // scales that by the grid and puts it over the picture from before. A refused beginMask's marker keeps nothing.
    // A clip keeps a copy of the picture at its clipBegin; its clipEnd puts back every pixel outside its rectangle.
    struct Open {
        const Item* mask;
        std::vector<uint32_t> under;
        const Item* clip = nullptr;
    };
    std::vector<Open> masks;
    int open = 0;
    auto pop = [&] {
        Open o = std::move(masks.back());
        masks.pop_back();
        if (o.clip) {
            --open;
            const Item& c = *o.clip;
            const int l = static_cast<int>(c.x * s.fw + 0.5f) - s.ox, t = static_cast<int>(c.y * s.fh + 0.5f) - s.oy;
            const int r = static_cast<int>((c.x + c.w) * s.fw + 0.5f) - s.ox, b = static_cast<int>((c.y + c.h) * s.fh + 0.5f) - s.oy;
            for (int y = 0; y < s.h; y++)
                for (int x = 0; x < s.w; x++)
                    if (x < l || x >= r || y < t || y >= b) s.px[static_cast<size_t>(y) * s.w + x] = o.under[static_cast<size_t>(y) * s.w + x];
            return;
        }
        if (!o.mask) return;
        --open;
        for (int y = 0; y < s.h; y++)
            for (int x = 0; x < s.w; x++) {
                const size_t i = static_cast<size_t>(y) * s.w + x;
                const uint32_t c = s.px[i], m = maskAt(*o.mask, s.fw, s.fh, s.ox + x, s.oy + y);
                auto scaled = [&](int shift) { return (((c >> shift) & 0xFF) * m + 127) / 255; };
                if (scaled(24)) over(o.under[i], scaled(0), scaled(8), scaled(16), scaled(24));
            }
        std::copy(o.under.begin(), o.under.end(), s.px);
    };
    for (auto& it : items) {
        if (it.kind == RECT_) {
            softRect(s, it);
        } else if (it.kind == TEXT_) {
            softText(s, it);
        } else if (it.kind == IMAGE_) {
            softImageItem(s, wic, it);
        } else if (it.kind == POLY_ || it.kind == LINE_) {
            softFill(s, softOutline(s, it), it.rgba);
        } else if (it.kind == MASK_ON_) {
            masks.push_back({it.mask.empty() ? nullptr : &it, {}});
            if (it.mask.empty()) continue;
            ++open;
            masks.back().under.assign(s.px, s.px + n);
            std::fill_n(s.px, n, 0u);
        } else if (it.kind == MASK_OFF_ || it.kind == CLIP_OFF_) {
            const bool clip = it.kind == CLIP_OFF_;
            auto o = std::find_if(masks.rbegin(), masks.rend(), [clip](const Open& m) { return (m.clip != nullptr) == clip; });
            if (o == masks.rend()) continue;  // an end without its begin does nothing
            for (size_t k = static_cast<size_t>(o - masks.rbegin()) + 1; k; --k) pop();
        } else if (it.kind == CLIP_ON_) {
            masks.push_back({nullptr, std::vector<uint32_t>(s.px, s.px + n), &it});
            ++open;
        } else if (it.kind == GRAD_) {
            softGradient(s, it);
        } else if (it.kind == ADD_) {
            if (open) continue;  // not inside a mask or a clip, as on the Direct2D path
            Soft::Image* img = softImage(s, wic, it.align);
            if (!img) continue;
            const RECT clip{s.ox, s.oy, s.ox + s.w, s.oy + s.h};
            addImage(s.px, s.w, s.ox, s.oy, clip, img->pixels(it.font), img->w, img->h, it.x * s.fw, it.y * s.fh,
                     (it.x + it.w) * s.fw, (it.y + it.h) * s.fh, it.rgba);
        }
    }
    while (!masks.empty()) pop();
}

// Wine's d2d1 makes a DC render target on a Direct3D 10.1 device, which Wine's d3d10core gets from dxgi.dll's
// DXGID3D10CreateDevice. A dxgi.dll without that export (DXVK's, which Wine setups load in place of Wine's own)
// does not fail the call: Wine aborts the whole process at it. So look before asking Direct2D. Under Wine only
// (ntdll exports wine_get_version): on Windows, loading dxgi.dll by bare name could load a game-folder proxy
// (ReShade, DXVK, Streamline) early, and one without the export would turn drawing to GDI for nothing.
bool dxgiCanMakeD3D10Device() {
    if (!GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return true;
    HMODULE dxgi = GetModuleHandleW(L"dxgi.dll");
    if (!dxgi) dxgi = LoadLibraryW(L"dxgi.dll");  // kept loaded: the game loads it anyway
    return dxgi && GetProcAddress(dxgi, "DXGID3D10CreateDevice");
}

// ---- Which window to cover -------------------------------------------------------------------------

enum class Why { Ok, NothingToDraw, NoForeground, OtherProcess, OwnWindow, Hidden, Minimized, Small };

bool ownClass(HWND h) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    return wcscmp(cls, L"ConsoleWindowClass") == 0 || wcscmp(cls, L"ViceHookOverlay") == 0;
}

// ---- The game in view while another program is in front ---------------------------------------------------------

// The game's window when none of ours is in front: this process's biggest visible window (not ours: console, overlay).
HWND biggestOwnWindow() {
    struct Best { HWND h; LONGLONG area; } best{nullptr, 0};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || IsIconic(h) || ownClass(h)) return TRUE;
        RECT cr{};
        GetClientRect(h, &cr);
        if (cr.right < 320 || cr.bottom < 180) return TRUE;
        auto* b = reinterpret_cast<Best*>(p);
        const LONGLONG area = LONGLONG(cr.right) * cr.bottom;
        if (area > b->area) *b = {h, area};
        return TRUE;
    }, reinterpret_cast<LPARAM>(&best));
    return best.h;
}

// A window above the game that doesn't hide it: the desktop and the taskbar, windows clicks go through (overlays such
// as Discord's or NVIDIA's), tool windows (notifications) and cloaked ones (other virtual desktops, suspended apps).
bool passOver(HWND h) {
    wchar_t cls[64] = {};
    GetClassNameW(h, cls, 64);
    if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
        !wcscmp(cls, L"Shell_SecondaryTrayWnd"))
        return true;
    const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW)) return true;
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked;
}

// Where a window can be seen: its visible frame (without the invisible resize border), within its own monitor, so a
// maximized window on the next monitor doesn't reach into the game's by those few pixels.
RECT seenRect(HWND h) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(h, &r);
    MONITORINFO mi{sizeof mi};
    if (GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)) {
        RECT clipped{};
        IntersectRect(&clipped, &r, &mi.rcMonitor);
        r = clipped;
    }
    return r;
}

// Per-monitor DPI on this thread while a check runs (restored after), so window rectangles from Windows and from DWM
// (DWMWA_EXTENDED_FRAME_BOUNDS, always physical pixels) are in the same pixels: a DPI-unaware thread gets scaled ones
// from the first.
struct PhysicalPixels {
    using Fn = HANDLE(WINAPI*)(HANDLE);
    static Fn set() {
        static Fn fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
        return fn;
    }
    HANDLE old = nullptr;
    PhysicalPixels() {
        if (Fn fn = set()) old = fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));  // PER_MONITOR_AWARE_V2
    }
    ~PhysicalPixels() {
        if (old) set()(old);
    }
    PhysicalPixels(const PhysicalPixels&) = delete;
    PhysicalPixels& operator=(const PhysicalPixels&) = delete;
};

thread_local HWND g_coveredBy = nullptr;  // the window inPlainView last found over the game, on this thread (the log)

// The game is in plain view: not minimized, and no window of another program above it covers any of its picture.
bool inPlainView(HWND game) {
    g_coveredBy = nullptr;
    const PhysicalPixels physical;  // any thread: the script thread asks too (gameInView, toasts)
    if (!game || !IsWindow(game) || !IsWindowVisible(game) || IsIconic(game)) return false;
    RECT cr{};
    GetClientRect(game, &cr);
    POINT a{0, 0}, b{cr.right, cr.bottom};
    ClientToScreen(game, &a);
    ClientToScreen(game, &b);
    const RECT pic{a.x, a.y, b.x, b.y};
    int seen = 0;
    for (HWND h = GetTopWindow(nullptr); h && h != game && seen < 4096; h = GetWindow(h, GW_HWNDNEXT), ++seen) {
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() || passOver(h)) continue;
        RECT r = seenRect(h), both{};
        if (IntersectRect(&both, &r, &pic)) { g_coveredBy = h; return false; }
    }
    return true;
}

// The game window still in view while another program is in front: the one we were on, else the biggest of ours.
HWND viewTarget(HWND last) {
    if (last && IsWindow(last) && inPlainView(last)) return last;
    HWND g = biggestOwnWindow();
    return g && inPlainView(g) ? g : nullptr;
}

std::mutex g_viewLock;
ULONGLONG g_viewAt = 0;
bool g_view = false;

// The window to draw over right now: the one in front, if it is one of this process's. While a small window of
// ours (a dialog) is in front, the last one stays. With another program in front, the game while it's in plain view.
// Null, with the reason, when none of that.
HWND pickTarget(HWND last, Why* why) {
    HWND fg = GetForegroundWindow();
    if (!fg) {
        if (HWND g = viewTarget(last)) { *why = Why::Ok; return g; }
        *why = Why::NoForeground;
        return nullptr;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    static bool s_viewLogged = false;
    if (pid != GetCurrentProcessId()) {
        if (HWND g = viewTarget(last)) {
            if (!s_viewLogged) vhLog("overlay: another program is in front, but the game is in plain view: the menu stays on it");
            s_viewLogged = true;
            *why = Why::Ok;
            return g;
        }
        s_viewLogged = false;
        *why = Why::OtherProcess;
        return nullptr;
    }
    s_viewLogged = false;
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

// A window, for the log: window, class, size, and the program it belongs to.
void describeWindow(HWND fg, char* out, size_t n) {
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
        case Why::OtherProcess: return "another program's window is in front and covers the game";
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

// Wine with its X11 driver (winex11.drv: native X11, XWayland, Gamescope), not Proton's native Wayland driver
// (winewayland.drv). On Windows, ntdll has no wine_get_version; GetModuleHandleW never loads a DLL.
bool wineX11() {
    static const bool yes = [] {
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        if (!nt || !GetProcAddress(nt, "wine_get_version")) return false;
        if (GetModuleHandleW(L"winewayland.drv") != nullptr) return false;
        char v[8] = {};
        const DWORD n = GetEnvironmentVariableA("PROTON_ENABLE_WAYLAND", v, sizeof(v));
        return !(n == 1 && v[0] == '1');
    }();
    return yes;
}

// No owner on Windows (see the top of this file): an owner on another thread attaches the two threads' input. Under
// Wine's X11 driver, owning it to the game window sets WM_TRANSIENT_FOR so it stays above borderless fullscreen.
HWND makeOverlay(HINSTANCE inst, HWND owner) {
    const DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST;
    HWND w = CreateWindowExW(ex, L"ViceHookOverlay", L"ViceHook", WS_POPUP, 0, 0, 1, 1, owner, nullptr, inst, nullptr);
    if (!w) vhLog("overlay: could not create the window (error %lu)", static_cast<unsigned long>(GetLastError()));
    return w;
}

// ---- Raised only when covered ----------------------------------------------------------------------------------------
// Another window above the overlay that hides part of it: a topmost window of another program made after it, a
// scaler's picture. The desktop, the taskbar, cloaked and invisible windows don't count, nor this process's own.
bool coveredAbove(HWND overlay) {
    RECT o{};
    if (!GetWindowRect(overlay, &o)) return false;
    int seen = 0;
    for (HWND h = GetTopWindow(nullptr); h && h != overlay && seen < 4096; h = GetWindow(h, GW_HWNDNEXT), ++seen) {
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId()) continue;
        wchar_t cls[64] = {};
        GetClassNameW(h, cls, 64);
        if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
            !wcscmp(cls, L"Shell_SecondaryTrayWnd"))
            continue;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked) continue;
        RECT r{}, both{};
        GetWindowRect(h, &r);
        if (IntersectRect(&both, &r, &o)) return true;
    }
    return false;
}

// ---- Capture-based scalers (Kerosene #61) ---------------------------------------------------------------------------
// Lossless Scaling and Magpie capture the screen around the game and show it again, scaled (and with frame generation),
// in a topmost window of their own. That capture took the overlay too, so the menu showed twice: in the scaled
// picture, and the real one over the game's own, smaller window. While one shows the game, the overlay is kept out of
// capture (WDA_EXCLUDEFROMCAPTURE, Windows 10 2004 and later) and drawn over the scaled picture instead.
bool scalerProcess(DWORD pid) {
    static std::vector<std::pair<DWORD, bool>> s_known;  // process id -> a scaler (a process's name doesn't change)
    for (auto& k : s_known)
        if (k.first == pid) return k.second;
    bool yes = false;
    if (HANDLE ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t exe[MAX_PATH] = {};
        DWORD len = MAX_PATH;
        if (QueryFullProcessImageNameW(ph, 0, exe, &len)) {
            const wchar_t* name = wcsrchr(exe, L'\\');
            name = name ? name + 1 : exe;
            yes = !_wcsicmp(name, L"LosslessScaling.exe") || !_wcsicmp(name, L"Magpie.exe");
        }
        CloseHandle(ph);
    }
    if (s_known.size() > 256) s_known.clear();
    s_known.push_back({pid, yes});
    return yes;
}

// A scaler's topmost window showing the game now (over half of the game's picture is under it), or null.
HWND findScaler(HWND game) {
    if (!game || !IsWindow(game)) return nullptr;
    RECT cr{};
    GetClientRect(game, &cr);
    POINT a{0, 0}, b{cr.right, cr.bottom};
    ClientToScreen(game, &a);
    ClientToScreen(game, &b);
    const RECT pic{a.x, a.y, b.x, b.y};
    const LONGLONG picArea = LONGLONG(pic.right - pic.left) * (pic.bottom - pic.top);
    if (picArea <= 0) return nullptr;
    int seen = 0;
    for (HWND h = GetTopWindow(nullptr); h && seen < 512; h = GetWindow(h, GW_HWNDNEXT), ++seen) {
        if (!(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST)) break;  // the topmost windows come first
        if (!IsWindowVisible(h) || IsIconic(h)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == GetCurrentProcessId() || !scalerProcess(pid)) continue;
        RECT r{}, both{};
        GetWindowRect(h, &r);
        if (!IntersectRect(&both, &r, &pic)) continue;
        if (LONGLONG(both.right - both.left) * (both.bottom - both.top) * 2 >= picArea) return h;
    }
    return nullptr;
}

// Where the scaler shows the game: its window's client area, with the game's shape kept (centred, bars around it), as
// Lossless Scaling and Magpie scale by default.
bool scaledPicture(HWND scaler, HWND game, POINT* org, int* w, int* h) {
    RECT sr{}, gr{};
    if (!GetClientRect(scaler, &sr) || !GetClientRect(game, &gr) || sr.right <= 0 || sr.bottom <= 0 || gr.right <= 0 ||
        gr.bottom <= 0)
        return false;
    POINT o{0, 0};
    ClientToScreen(scaler, &o);
    const double k = std::min(double(sr.right) / gr.right, double(sr.bottom) / gr.bottom);
    *w = std::max(1, int(gr.right * k + 0.5));
    *h = std::max(1, int(gr.bottom * k + 0.5));
    org->x = o.x + (sr.right - *w) / 2;
    org->y = o.y + (sr.bottom - *h) / 2;
    return true;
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

std::atomic<bool> g_snapAsked;
std::atomic<HWND> g_owner;  // the game window: the one the overlay covers, else the biggest of ours (overlay thread)

// Whether a toast drawn now can be seen; its time starts only then: the game window is in front, or in plain view with
// another program in front. overlaytest, with no game window, sets its own.
bool toastsSeen() {
    HWND o = g_owner.load();
    if (!o || !IsWindow(o) || IsIconic(o)) return false;
    return GetForegroundWindow() == o || overlayGameInView();
}
bool (*g_toastsSeen)() = toastsSeen;

// The overlay's own picture, as it goes to the window: ViceOverlay.png beside ViceHook.dll (premultiplied BGRA, the
// part with something drawn on it, at its place in the game window logged). For pictures of the menu: a capture of
// the game window doesn't see the overlay, and a capture of the screen would take whatever else is on it.
// WDA_EXCLUDEFROMCAPTURE is Windows 10 2004 (build 19041) and later; before it, Windows takes it as WDA_MONITOR, which
// shows the window black in captures and could black out a scaler's picture.
bool canExcludeFromCapture() {
    static const bool yes = [] {
        using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto get = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
        OSVERSIONINFOW v{sizeof(v)};
        return get && get(&v) == 0 && (v.dwMajorVersion > 10 || (v.dwMajorVersion == 10 && v.dwBuildNumber >= 19041));
    }();
    return yes;
}

void saveSnapshot(IWICImagingFactory* wic, void* bits, int w, int h, POINT at) {
    std::wstring path = vhDir() + L"\\ViceOverlay.png";
    IWICBitmap* bmp = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
    bool ok = wic && bits &&
              SUCCEEDED(wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, w * h * 4,
                                                    static_cast<BYTE*>(bits), &bmp)) &&
              SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
              SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
              SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->SetSize(w, h)) &&
              SUCCEEDED(frame->SetPixelFormat(&fmt)) && SUCCEEDED(frame->WriteSource(bmp, nullptr)) &&
              SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    for (IUnknown* u : {static_cast<IUnknown*>(frame), static_cast<IUnknown*>(enc), static_cast<IUnknown*>(stream),
                        static_cast<IUnknown*>(bmp)})
        if (u) u->Release();
    if (ok) vhLog("overlay: saved ViceOverlay.png, %dx%d at %ld,%ld in the game window", w, h, at.x, at.y);
    else vhLog("overlay: ViceOverlay.png not saved");
}

// ---- B14: the phone's screen. A recorded layer (layerBegin to layerEnd), painted as a 512 x 1024 picture of its own with the
// same Direct2D target (bound to a second picture in memory for the paint; every paint of the window binds its own first) and
// handed to present.cpp (phonePictureSet), which draws it on the phone's screen inside the game's frame. Painted again when
// the layer is recorded again. Defined below, with the layers.
std::atomic<int> g_phoneLayer{0};
struct PhonePaint {
    HDC dc = nullptr;
    HBITMAP dib = nullptr;
    uint32_t* bits = nullptr;
    int layer = 0, version = -2;
    bool shown = false;
    int fails = 0;
};
void phonePaintTick(ID2D1DCRenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, PhonePaint& pp);

// ---- Timings (ViceHook.ini [debug] perf_log=1, or a plugin's setPerfLog) -------------------------------

struct OverlayPerf {
    long full = 0, part = 0, same = 0;  // repaints of the whole window, of a part, and new lists that looked the same
    PerfStat paint, present;
    double pixels = 0, wholePixels = 0;  // painted, and what whole repaints would have painted
    double since = 0;
    void log() {
        const long n = full + part;
        if (n + same == 0) return;
        vhLog("perf: overlay, %.0f s: %ld repaints (%ld of a part, %ld whole), %ld new lists that changed nothing on "
              "screen; painting avg %.2f ms, max %.2f; handing it to Windows avg %.2f ms, max %.2f; %.1f Mpx painted, "
              "%.0f%% of whole repaints; %zu text layouts kept",
              (perfMs() - since) / 1000.0, n, part, full, same, paint.avg(), paint.max, present.avg(), present.max,
              pixels / 1e6, wholePixels > 0 ? 100.0 * pixels / wholePixels : 0.0, g_laidCount);
    }
};

DWORD WINAPI overlayThread(void*) {
    const bool perMonitor = setPerMonitorDpi();
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"ViceHookOverlay";
    RegisterClassW(&wc);

    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dw = nullptr;
    bool soft = FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
                FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                           reinterpret_cast<IUnknown**>(&dw)));
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        vhLog("overlay: no Windows Imaging Component, images are off");
    // A software target first: the picture ends up in a DIB in memory anyway, and a hardware one would render on the
    // GPU and read every repaint back (a 4K frame is 33 MB), competing with the layer's own GPU work. The default type
    // if that is refused. 96 dpi: one unit is one pixel whatever this thread's DPI awareness (the layout is in pixels).
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                              96.f, 96.f);
    ID2D1DCRenderTarget* rt = nullptr;
    const bool noD3D10 = !soft && !dxgiCanMakeD3D10Device();
    if (!soft && !noD3D10 && FAILED(d2d->CreateDCRenderTarget(&props, &rt))) {
        rt = nullptr;
        props.type = D2D1_RENDER_TARGET_TYPE_DEFAULT;
        if (FAILED(d2d->CreateDCRenderTarget(&props, &rt))) rt = nullptr;
    }
    if (rt) {
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    } else {
        soft = true;
        g_softText = true;
        vhLog(noD3D10 ? "overlay: dxgi.dll has no DXGID3D10CreateDevice (DXVK's?), which Direct2D's DC target needs: "
                        "drawing in software, text with GDI"
                      : "overlay: no Direct2D DC target here (Wine?): drawing in software, text with GDI");
    }
    Soft sw;

    HWND overlay = nullptr, target = nullptr;
    HDC mem = CreateCompatibleDC(nullptr);
    sw.dc = CreateCompatibleDC(nullptr);
    HBITMAP dib = nullptr;
    void* dibBits = nullptr;
    int dibW = 0, dibH = 0;
    bool shown = false;
    bool again = false;  // paint once more on the next pass (just shown)
    std::vector<Item> items;
    Why lastWhy = Why::Ok;
    HWND lastFg = nullptr, placedOn = nullptr;
    POINT placedAt{-32768, -32768}, lastOrg{-32768, -32768};
    int lastW = 0, lastH = 0, placedW = 0, placedH = 0, placedLogs = 0, routineLogs = 0, oddLogs = 0, failures = 0;
    ULONGLONG raisedAt = 0, scalerAt = 0;
    HWND scaler = nullptr, loggedScaler = nullptr;
    bool excluded = false;                        // the overlay kept out of capture by us (a scaler), not by a plugin
    bool excludeRefusedSaid = false;              // Windows refused it: said once, not every second
    std::vector<Item> painted;                    // the list the picture shows (Direct2D)
    std::vector<dirty::Box> paintedBoxes, boxes;  // its items' boxes; the new list's
    bool repaintAll = false;                      // the last paint failed: the whole window next
    bool partialOk = true;                        // Windows takes part-window updates
    int drawFails = 0;
    OverlayPerf ovPerf;
    bool inFrameShown = false;  // the picture went into the game's frame (present.cpp), the window hidden
    PhonePaint phonePaint;      // B14
    vhLog("overlay: ready, covering the game window in front or in plain view (per-monitor DPI %s, %s)",
          perMonitor ? "on" : "off", soft ? "drawn in software" : "Direct2D");

    for (;;) {
        WaitForSingleObject(g_wake, again ? 30 : 250);
        openGamePictures();
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        bool newList;
        {
            std::lock_guard<std::mutex> lock(g_lock);
            newList = g_dirty;
            g_dirty = false;
            if (newList) items = g_published;
        }
        tendTextures(soft ? &sw : nullptr);
        if (!soft && rt) phonePaintTick(rt, dw, wic, phonePaint);  // B14
        const ULONGLONG now = GetTickCount64();
        if (!g_perfLog.load(std::memory_order_relaxed)) {
            ovPerf = OverlayPerf();
        } else if (ovPerf.since > 0 && perfMs() - ovPerf.since >= 10000) {
            ovPerf.log();
            ovPerf = OverlayPerf();
            ovPerf.since = perfMs();
        }
        if (items.empty()) lastWhy = Why::Ok;  // the next time a menu can't be seen, say why again

        // Which window to cover, decided every time.
        Why why = Why::NothingToDraw;
        HWND want = items.empty() ? nullptr : pickTarget(target, &why);
        if (want) g_owner = want;
        else if (HWND o = g_owner.load(); !o || !IsWindow(o)) g_owner = findGameWindow();
        // A snapshot is painted even while the game can't be seen (not shown): on the game window.
        const bool snap = g_snapAsked.load() && !items.empty();
        if (g_snapAsked.load() && items.empty()) {  // nothing is drawn: the picture is the game window, all transparent
            RECT cr{};
            const HWND o = g_owner.load();
            if (o && IsWindow(o) && GetClientRect(o, &cr) && cr.right > 0 && cr.bottom > 0 && g_snapAsked.exchange(false)) {
                std::vector<uint32_t> none(static_cast<size_t>(cr.right) * cr.bottom, 0);
                saveSnapshot(wic, none.data(), cr.right, cr.bottom, POINT{0, 0});
            }
        }
        HWND paintOn = want;
        // In the game's frame (in_frame=1) the picture goes in whichever window is in front: painted on the game window
        const bool inFrame = !items.empty() && frameInFrameNow();
        if (!want && (snap || inFrame)) {
            HWND o = g_owner.load();
            if (o && IsWindow(o) && !IsIconic(o)) paintOn = o;
        }
        if (!want) {
            if (shown && !inFrameShown) ShowWindow(overlay, SW_HIDE);
            if (!inFrame) shown = false, framePicture(nullptr, 0, 0, RECT{}, 0, 0);
            // Say why the menu can't be seen, once per reason and window in front. Another program being in front is
            // routine (alt-tab), so that is logged a few times only; anything else a few more.
            HWND fgNow = GetForegroundWindow();
            const bool routine = why == Why::OtherProcess || why == Why::NoForeground;
            int& logged = routine ? routineLogs : oddLogs;
            if (!inFrame && !items.empty() && (why != lastWhy || fgNow != lastFg) && logged < (routine ? 5 : 10)) {
                lastWhy = why;
                lastFg = fgNow;
                logged++;
                char fg[320];
                describeWindow(fgNow, fg, sizeof fg);
                char over[320] = "";
                if (why == Why::OtherProcess && g_coveredBy && g_coveredBy != fgNow)
                    describeWindow(g_coveredBy, over, sizeof over);
                vhLog("overlay: a menu is drawn but not shown: %s (in front: %s%s%s)", whyText(why), fg,
                      over[0] ? "; over the game: " : "", over);
            }
            if (!paintOn) continue;
        } else if (want != target || !overlay || !IsWindow(overlay)) {
            if (overlay) DestroyWindow(overlay);
            overlay = makeOverlay(wc.hInstance, wineX11() ? want : nullptr);
            shown = false;
            excluded = false;  // a new window starts visible to capture
            scalerAt = 0;      // and is checked for a scaler at once
            if (!overlay) {
                target = nullptr;
                continue;
            }
            target = want;
        }

        // A scaler showing the game (looked for once a second): out of its capture, over its picture.
        if (want && now - scalerAt >= 1000) {
            scalerAt = now;
            scaler = findScaler(target);
            if (scaler != loggedScaler) {
                char who[320];
                describeWindow(scaler, who, sizeof who);
                if (scaler)
                    vhLog("overlay: a scaler shows the game (%s): the overlay is kept out of its capture and drawn over "
                          "its picture", who);
                else
                    vhLog("overlay: no scaler shows the game any more");
                loggedScaler = scaler;
            }
            const DWORD kExclude = 0x00000011;  // WDA_EXCLUDEFROMCAPTURE (Windows 10 2004 and later)
            DWORD cur = 0;
            GetWindowDisplayAffinity(overlay, &cur);
            if (scaler && cur != kExclude && canExcludeFromCapture()) {
                if (SetWindowDisplayAffinity(overlay, kExclude)) excluded = true;
                else if (!excludeRefusedSaid) {
                    excludeRefusedSaid = true;
                    vhLog("overlay: Windows refused to keep the overlay out of capture (error %lu): the scaler can show "
                          "the menu twice (said once)", static_cast<unsigned long>(GetLastError()));
                }
            } else if (!scaler && excluded) {
                if (cur == kExclude) SetWindowDisplayAffinity(overlay, 0);  // WDA_NONE (a plugin can set it again)
                excluded = false;
            }
        }

        RECT cr;
        if (!GetClientRect(paintOn, &cr)) continue;
        POINT org{0, 0};
        ClientToScreen(paintOn, &org);
        int w = std::min<LONG>(cr.right, 16384), h = std::min<LONG>(cr.bottom, 16384);
        if (want && scaler && IsWindow(scaler) && !frameInFrameNow()) {
            POINT so{};
            int sw2 = 0, sh2 = 0;
            if (scaledPicture(scaler, target, &so, &sw2, &sh2))
                org = so, w = std::min(sw2, 16384), h = std::min(sh2, 16384);
        }
        if (w <= 0 || h <= 0) continue;
        // Repaint on a new list, on coming back into view, or when the window moved or resized.
        const bool moved = org.x != lastOrg.x || org.y != lastOrg.y || w != lastW || h != lastH;
        lastOrg = org;
        lastW = w;
        lastH = h;
        if (!newList && shown && !moved && !again && !snap && !repaintAll) {
            // Kept above the game: a window made topmost after this one (a scaler's picture) would cover it. Raised
            // only then: raising it every half second moved it in the z-order for nothing.
            if (overlay && !inFrameShown && now - raisedAt >= 500) {
                raisedAt = now;
                if (coveredAbove(overlay))
                    SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            continue;
        }
        const bool fresh = !shown || moved || again || snap || repaintAll;  // the whole picture, not the part changed
        again = false;
        const bool perf = g_perfLog.load(std::memory_order_relaxed);
        if (perf && ovPerf.since == 0) ovPerf.since = perfMs();

        // Direct2D paints the whole window's picture (then only the part that changed, on later passes); software
        // only the box around what is drawn.
        RECT box{0, 0, w, h};
        if (soft) {
            sw.fw = w;
            sw.fh = h;
            if (!softBounds(sw, wic, items, &box)) {
                if (shown) ShowWindow(overlay, SW_HIDE);
                shown = false;
                framePicture(nullptr, 0, 0, RECT{}, 0, 0);
                continue;
            }
        }
        const int bw = box.right - box.left, bh = box.bottom - box.top;
        if (bw != dibW || bh != dibH) {
            BITMAPINFO bi{};
            bi.bmiHeader = {sizeof(BITMAPINFOHEADER), bw, -bh, 1, 32, BI_RGB};
            void* bits = nullptr;
            HBITMAP freshDib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!freshDib) {
                vhLog("overlay: could not make a %dx%d picture (error %lu)", bw, bh,
                      static_cast<unsigned long>(GetLastError()));
                repaintAll = true;  // the size is recorded as painted: the next pass must paint it all, not a part
                continue;
            }
            SelectObject(mem, freshDib);  // before deleting the old one: a selected bitmap cannot be deleted
            if (dib) DeleteObject(dib);
            dib = freshDib;
            dibBits = bits;
            dibW = bw;
            dibH = bh;
            if (!soft) {
                RECT all{0, 0, w, h};
                rt->BindDC(mem, &all);  // bound before anything is decoded for it (the boxes below decode images)
            }
        }

        const dirty::Box whole{0, 0, static_cast<float>(w), static_cast<float>(h)};
        dirty::Box area = whole;
        bool part = false;
        RECT r = box;
        double t0 = 0, t1 = 0;
        if (soft) {
            t0 = perf ? perfMs() : 0;
            sw.px = static_cast<uint32_t*>(dibBits);
            sw.w = bw;
            sw.h = bh;
            sw.ox = box.left;
            sw.oy = box.top;
            softPaint(sw, wic, items);
            GdiFlush();
            t1 = perf ? perfMs() : 0;
            area = {static_cast<float>(box.left), static_cast<float>(box.top), static_cast<float>(box.right),
                    static_cast<float>(box.bottom)};
        } else {
            // The part that changed: only that is painted again and handed to Windows (every repaint used to paint
            // the whole window, 3.7 million pixels at 1440p, for a highlight that moved). The whole window when it was
            // just shown, moved or resized, for a snapshot, or after a failure.
            g_texFrame++;  // a frame for the decoded images kept (kDecodedMax): those boxed or drawn now are kept
            if (!fresh) {
                area = dirty::snap(dirty::changed(painted, paintedBoxes, items, boxes,
                                                  [&](const Item& it) { return itemBox(rt, dw, wic, it, w, h); }),
                                   w, h);
                if (area.empty()) {  // a new list, but nothing on screen changed (a text with no ink, an image not there)
                    painted = items;
                    paintedBoxes.swap(boxes);
                    if (perf) ovPerf.same++;
                    continue;
                }
                part = area.area() < 0.6f * whole.area();  // most of it: the whole window is as cheap, and simpler
                if (!part) area = whole;
            } else {
                boxes.resize(items.size());
                for (size_t i = 0; i < items.size(); ++i) boxes[i] = itemBox(rt, dw, wic, items[i], w, h);
            }
            r = {static_cast<LONG>(area.l), static_cast<LONG>(area.t), static_cast<LONG>(area.r),
                 static_cast<LONG>(area.b)};
            t0 = perf ? perfMs() : 0;
            rt->BindDC(mem, &r);  // the target is that part of the picture alone: nothing else is cleared or copied
            rt->BeginDraw();
            const HRESULT midway =
                paintArea(rt, dw, wic, items, &boxes, w, h, area, static_cast<uint32_t*>(dibBits), w);
            HRESULT drawn = rt->EndDraw();
            if (SUCCEEDED(drawn)) drawn = midway;
            t1 = perf ? perfMs() : 0;
            dropOldLayouts();
            if (FAILED(drawn)) {
                if (drawFails++ < 5)
                    vhLog("overlay: Direct2D couldn't paint (0x%08lX): the whole window again shortly",
                          static_cast<unsigned long>(drawn));
                repaintAll = true;  // the picture may be half painted: show it, then paint it all again (250 ms at most)
            } else {
                repaintAll = false;
            }
        }

        if (g_snapAsked.exchange(false)) saveSnapshot(wic, dibBits, bw, bh, POINT{box.left, box.top});
        if (!want && !inFrame) continue;  // painted for the snapshot only: the game can't be seen
        if (inFrame) {  // into the game's frame: the window stays hidden
            framePicture(static_cast<uint32_t*>(dibBits), bw, bh, box, w, h);
            if (overlay && IsWindowVisible(overlay)) ShowWindow(overlay, SW_HIDE);
            shown = inFrameShown = true;  // for repainting: the picture is up
            lastWhy = Why::Ok;
            painted = items;
            paintedBoxes.swap(boxes);
            continue;
        }
        if (inFrameShown) {  // frames stopped: back to the window, shown again below
            inFrameShown = false;
            shown = false;
            framePicture(nullptr, 0, 0, RECT{}, 0, 0);
        }

        POINT src{0, 0};
        POINT dst{org.x + box.left, org.y + box.top};
        SIZE size{bw, bh};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        // Shown before the picture goes in, and painted once more after: Wine's Wayland driver gives a window its
        // surface when it is shown, and a picture handed over while it was hidden never appears (a menu that does not
        // change then stays invisible until something on it changes).
        if (!shown) {
            ShowWindow(overlay, SW_SHOWNOACTIVATE);
            SetWindowPos(overlay, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            raisedAt = now;
            again = true;
        }
        BOOL ok = FALSE;
        if (part && partialOk) {
            // Windows copies only the changed part into the window's picture.
            UPDATELAYEREDWINDOWINFO u{sizeof(u), nullptr, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA, &r};
            ok = UpdateLayeredWindowIndirect(overlay, &u);
            if (!ok) {
                const DWORD err = GetLastError();
                // Off for good only if a whole-window update works where it didn't (a window being destroyed fails both).
                if (UpdateLayeredWindow(overlay, nullptr, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA)) {
                    ok = TRUE;
                    partialOk = false;
                    vhLog("overlay: Windows refused a part-window update (error %lu): whole-window updates from now on",
                          static_cast<unsigned long>(err));
                }
            }
        }
        if (!ok) ok = UpdateLayeredWindow(overlay, nullptr, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);
        if (!ok) {
            failures++;
            if (failures <= 10)
                vhLog("overlay: UpdateLayeredWindow failed (error %lu, %d in a row), making the window again",
                      static_cast<unsigned long>(GetLastError()), failures);
            DestroyWindow(overlay);
            overlay = nullptr;
            target = nullptr;
            shown = false;
            again = false;
            continue;
        }
        failures = 0;
        shown = true;
        lastWhy = Why::Ok;
        painted = items;
        paintedBoxes.swap(boxes);
        if (perf) {
            const double t2 = perfMs();
            (part ? ovPerf.part : ovPerf.full)++;
            ovPerf.paint.add(t1 - t0);
            ovPerf.present.add(t2 - t1);
            ovPerf.pixels += area.area();
            ovPerf.wholePixels += whole.area();
        }
        // One line each time it lands somewhere new (another window, a move, a resize), 20 at most.
        if ((target != placedOn || org.x != placedAt.x || org.y != placedAt.y || w != placedW || h != placedH) &&
            placedLogs++ < 20)
            logPlacement("covering", target, overlay, dst, bw, bh);
        placedOn = target;
        placedAt = org;
        placedW = w;
        placedH = h;
    }
}

}  // namespace

float g_testW, g_testH;  // overlaySizeForTest
void overlaySizeForTest(float w, float h) { g_testW = w, g_testH = h; }
bool overlayClientSize(float* w, float* h) {
    if (g_testW > 0) return *w = g_testW, *h = g_testH, true;
    RECT r{};
    const HWND game = g_owner.load();
    if (!game || !GetClientRect(game, &r) || r.right <= 0 || r.bottom <= 0) return false;
    *w = static_cast<float>(r.right), *h = static_cast<float>(r.bottom);
    return true;
}

void overlaySnapshot() { g_snapAsked = true; }

void overlayPreloadStop() {
    HANDLE t;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (!g_preloadThread) return;
        g_preloadStop = true;
        t = g_preloadThread;
    }
    g_preloadCv.notify_all();
    WaitForSingleObject(t, INFINITE);  // at most one decode to finish
    CloseHandle(t);
    std::lock_guard<std::mutex> lock(g_texLock);
    g_preloadThread = nullptr;
    g_preloadStop = false;
}

void overlayStart() {
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE t = CreateThread(nullptr, 0, overlayThread, nullptr, 0, nullptr)) CloseHandle(t);
}

void overlayBeginFrame() {
    std::lock_guard<std::mutex> lock(g_buildLock);
    g_building.clear();
}

// Bottom left, newest at the bottom; each fades out at the end. The 5 oldest are drawn, and the rest wait their turn.
// A toast's time starts when it can first be seen: not while the player is in another window, where the overlay hides.
void overlayToasts() {
    const bool seen = g_toastsSeen();
    std::lock_guard<std::mutex> lock(g_toastLock);
    ULONGLONG now = GetTickCount64();
    g_toasts.erase(std::remove_if(g_toasts.begin(), g_toasts.end(),
                                  [&](const Toast& t) { return t.until && now >= t.until; }),
                   g_toasts.end());
    const size_t shown = std::min(g_toasts.size(), kToastsShown);
    for (size_t i = 0; seen && i < shown; i++)
        if (!g_toasts[i].until) g_toasts[i].until = now + kToastMs;
    float y = 0.86f;
    for (auto it = g_toasts.rend() - shown; it != g_toasts.rend(); ++it, y -= 0.046f) {
        ULONGLONG left = it->until - now;
        float fade = left < kFadeMs ? static_cast<float>(left) / kFadeMs : 1.f;
        auto alpha = [&](uint32_t rgba) { return (rgba & 0xFFFFFF00) | static_cast<uint32_t>((rgba & 0xFF) * fade); };
        build({RECT_, 0.015f, y, 0.30f, 0.040f, alpha(0x0E1118E8), 0, {}});
        build({RECT_, 0.015f, y, 0.004f, 0.040f, alpha(0xFF3E9AFF), 0, {}});
        build({TEXT_, 0.026f, y + 0.009f, 0, 0.019f, alpha(0xF2F2F7FF), 0, it->text});
    }
}

// ---- Cached layers and blur (B29)
namespace {
struct Layer {
    std::vector<Item> items;
    int version = 0;
    bool live = false;
};
std::mutex g_layerLock;
std::vector<Layer> g_layers;  // layer N is g_layers[N - 1]
constexpr size_t kLayersMax = 1024, kLayerItemsMax = 65536;
std::vector<Item> g_lastRaw;  // the last frame's list with its layers and blurs as drawn, when it had any
std::mutex g_blurLock;
std::vector<OverlayBlur> g_blurs;  // this frame's, for the present hook

void moveItem(Item& it, float dx, float dy) {
    if (it.kind == MASK_ON_ || it.kind == MASK_OFF_) return;  // a mask's grid is the whole window's
    if (it.kind == POLY_ || it.kind == LINE_) {  // their points; x and y are unused
        for (size_t i = 0; i + 1 < it.pts.size(); i += 2) it.pts[i] += dx, it.pts[i + 1] += dy;
        return;
    }
    it.x += dx, it.y += dy;
}
// The list as painting takes it: each layer's items in its place (layers in layers too, 4 deep), the blurs apart.
// Under g_layerLock.
void expandList(const std::vector<Item>& in, float dx, float dy, int depth, std::vector<Item>& out, std::vector<OverlayBlur>& blurs) {
    for (const Item& it : in) {
        if (it.kind == LAYER_) {
            if (depth < 4 && it.align >= 1 && it.align <= static_cast<int>(g_layers.size()) && g_layers[it.align - 1].live)
                expandList(g_layers[it.align - 1].items, dx + it.x, dy + it.y, depth + 1, out, blurs);
        } else if (it.kind == BLUR_) {
            blurs.push_back({it.x + dx, it.y + dy, it.w, it.h, it.pts.empty() ? 0.f : it.pts[0]});
        } else {
            out.push_back(it);
            if (dx != 0 || dy != 0) moveItem(out.back(), dx, dy);
        }
    }
}
void phonePaintTick(ID2D1DCRenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, PhonePaint& pp) {
    constexpr int W = 512, H = 1024;  // the phone's screen texture
    const int layer = g_phoneLayer.load();
    if (!layer && !pp.shown) return;
    std::vector<Item> items;
    int version = -2;  // no layer
    if (layer) {
        std::lock_guard<std::mutex> lock(g_layerLock);
        if (layer <= static_cast<int>(g_layers.size()) && g_layers[layer - 1].live) {
            version = g_layers[layer - 1].version;
            if (pp.shown && pp.layer == layer && pp.version == version) return;  // nothing changed
            std::vector<OverlayBlur> blurs;
            expandList(g_layers[layer - 1].items, 0, 0, 0, items, blurs);
        }
    }
    if (version == -2) {  // none, or it was freed: the game's own screen again
        if (pp.shown) phonePictureSet(nullptr, 0, 0), pp.shown = false;
        pp.layer = layer, pp.version = -2;
        return;
    }
    if (!pp.dib) {
        pp.dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
        void* bits = nullptr;
        pp.dib = pp.dc ? CreateDIBSection(pp.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!pp.dib) {
            if (pp.fails++ < 3) vhLog("overlay: could not make the phone screen's picture (error %lu)", static_cast<unsigned long>(GetLastError()));
            return;
        }
        SelectObject(pp.dc, pp.dib);
        pp.bits = static_cast<uint32_t*>(bits);
    }
    RECT all{0, 0, W, H};
    rt->BindDC(pp.dc, &all);
    std::vector<dirty::Box> boxes(items.size());
    for (size_t i = 0; i < items.size(); ++i) boxes[i] = itemBox(rt, dw, wic, items[i], W, H);
    rt->BeginDraw();
    const HRESULT midway = paintArea(rt, dw, wic, items, &boxes, W, H, dirty::Box{0, 0, static_cast<float>(W), static_cast<float>(H)}, pp.bits, W);
    HRESULT drawn = rt->EndDraw();
    if (SUCCEEDED(drawn)) drawn = midway;
    if (FAILED(drawn)) {
        if (pp.fails++ < 3) vhLog("overlay: Direct2D couldn't paint the phone screen's layer (0x%08lX)", static_cast<unsigned long>(drawn));
        return;
    }
    phonePictureSet(pp.bits, W, H);
    pp.layer = layer, pp.version = version, pp.shown = true;
}
void setBlurs(std::vector<OverlayBlur>&& b) {
    std::lock_guard<std::mutex> lock(g_blurLock);
    g_blurs.swap(b);
}
}  // namespace

bool phoneScreenLayer(int layer) {  // B14: which recorded layer is the phone's screen (0: none, the game's own)
    if (layer) {
        std::lock_guard<std::mutex> lock(g_layerLock);
        if (layer < 1 || layer > static_cast<int>(g_layers.size()) || !g_layers[layer - 1].live) return false;
    }
    g_phoneLayer = layer;
    if (g_wake) SetEvent(g_wake);
    return true;
}

void overlayLayerStop() {
    if (t_recording) layerEnd();
}

void overlayBlurRects(std::vector<OverlayBlur>* out) {
    std::lock_guard<std::mutex> lock(g_blurLock);
    *out = g_blurs;
}

void overlayEndFrame() {
    std::lock_guard<std::mutex> lock(g_lock);
    std::lock_guard<std::mutex> building(g_buildLock);
    const bool special = std::any_of(g_building.begin(), g_building.end(), [](const Item& it) { return it.kind == LAYER_ || it.kind == BLUR_; });
    if (!special) {
        if (!g_lastRaw.empty()) g_lastRaw.clear(), setBlurs({});
        if (g_building == g_published) return;  // nothing changed: no repaint
        g_published.swap(g_building);
    } else {
        // the same layers (and versions), offsets and blurs as the last frame: nothing to put together again
        if (g_building == g_lastRaw) return;
        std::vector<Item> out;
        std::vector<OverlayBlur> blurs;
        {
            std::lock_guard<std::mutex> layers(g_layerLock);
            expandList(g_building, 0, 0, 0, out, blurs);
        }
        g_lastRaw.swap(g_building);
        setBlurs(std::move(blurs));
        if (out == g_published) return;
        g_published.swap(out);
    }
    g_dirty = true;
    SetEvent(g_wake);
}

VH_API int layerBegin(int layer) {
    if (t_recording) return -1;
    std::lock_guard<std::mutex> lock(g_layerLock);
    if (layer == 0) {
        for (size_t i = 0; i < g_layers.size() && !layer; i++)
            if (!g_layers[i].live) layer = static_cast<int>(i + 1);
        if (!layer) {
            if (g_layers.size() >= kLayersMax) return -1;
            g_layers.emplace_back();
            layer = static_cast<int>(g_layers.size());
        }
        g_layers[layer - 1].live = true;
    } else if (layer < 1 || layer > static_cast<int>(g_layers.size()) || !g_layers[layer - 1].live) {
        return -1;
    }
    t_recording = layer;
    t_recorded.clear();
    return layer;
}

VH_API void layerEnd() {
    if (!t_recording) return;
    std::vector<Item> items;
    items.swap(t_recorded);
    const int layer = t_recording;
    t_recording = 0;
    if (items.size() > kLayerItemsMax) items.resize(kLayerItemsMax);
    std::lock_guard<std::mutex> lock(g_layerLock);
    Layer& l = g_layers[layer - 1];
    if (!l.live || l.items == items) return;  // freed meanwhile, or the same draws: nothing changes
    l.items.swap(items);
    l.version++;
    if (g_phoneLayer.load() == layer && g_wake) SetEvent(g_wake);  // B14: the phone's screen is painted again
}

VH_API void layerDraw(int layer, float dx, float dy) {
    if (!(std::abs(dx) <= 1e6f && std::abs(dy) <= 1e6f)) return;
    int version;
    {
        std::lock_guard<std::mutex> lock(g_layerLock);
        if (layer < 1 || layer > static_cast<int>(g_layers.size()) || !g_layers[layer - 1].live) return;
        version = g_layers[layer - 1].version;
    }
    Item it{LAYER_, dx, dy, 0, 0, 0, layer, {}};
    it.font = version;
    build(std::move(it));
}

VH_API void layerFree(int layer) {
    std::lock_guard<std::mutex> lock(g_layerLock);
    if (layer < 1 || layer > static_cast<int>(g_layers.size())) return;
    Layer& l = g_layers[layer - 1];
    l.items = {}, l.live = false, l.version++;
}

VH_API void drawBlur(float x, float y, float w, float h, float strength, uint32_t tint) {
    if (!(std::abs(x) <= 1e6f && std::abs(y) <= 1e6f && w > 0 && h > 0 && w <= 1e6f && h <= 1e6f && strength >= 0 && strength <= 1)) return;
    Item it{BLUR_, x, y, w, h, 0, 0, {}};
    it.pts = {strength};
    build(std::move(it));
    if (tint & 0xFF) build({RECT_, x, y, w, h, tint, 0, {}});
}

VH_API void drawRect(float x, float y, float w, float h, uint32_t rgba) {
    if ((rgba & 0xFF) == 0) return;
    build({RECT_, x, y, w, h, rgba, 0, {}});
}

VH_API void drawText(const char* utf8, float x, float y, float size, uint32_t rgba, int align) {
    if (!utf8 || (rgba & 0xFF) == 0) return;
    build({TEXT_, x, y, 0, size, rgba, align, wide(utf8)});
}

// The calls below take no NaN or infinity anywhere: a NaN never equals itself, so the list would look changed every
// frame and the overlay would repaint forever. Nor a number past 1e6 either way: times the window's size, it can
// become infinity.
static bool usable(float f) { return std::abs(f) <= 1e6f; }  // false for a NaN too
static bool allFinite(std::initializer_list<float> v) { return std::all_of(v.begin(), v.end(), usable); }

VH_API void drawTextFont(const char* utf8, float x, float y, float size, uint32_t rgba, int align, int font) {
    if (!utf8 || (rgba & 0xFF) == 0 || !allFinite({x, y, size})) return;
    Item it{TEXT_, x, y, 0, size, rgba, align, wide(utf8)};
    it.font = fontKnown(font) ? font : 0;
    build(std::move(it));
}

// The weight createFont asks for: 1 to 999 (DirectWrite's range); 0, or anything else out of range, is regular.
static int fontWeight(int weight) { return weight >= 1 && weight <= 999 ? weight : 400; }

VH_API int createFont(const char* utf8, int weight, BOOL italic) {
    if (!utf8 || !*utf8) return -1;
    const std::wstring given = wide(utf8);
    // A file (relative to ViceHook's folder, as createTexture), or else an installed family.
    std::wstring path = given;
    const bool relative = path.size() < 2 || (path[1] != L':' && path[0] != L'\\' && path[0] != L'/');
    if (relative) path = vhDir() + L"\\" + path;
    const DWORD attr = GetFileAttributesW(path.c_str());
    const bool isFile = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
    OwnFont f;
    fontfile::Names names;
    if (isFile) {
        wchar_t full[MAX_PATH * 2];
        const DWORD n = GetFullPathNameW(path.c_str(), MAX_PATH * 2, full, nullptr);
        if (n && n < MAX_PATH * 2) path = full;
        f.file = path;
        // Its names, from the file: a font at all, and the family GDI knows it by.
        std::vector<uint8_t> data;
        if (FILE* fp = _wfopen(path.c_str(), L"rb")) {
            fseek(fp, 0, SEEK_END);
            const long size = ftell(fp);
            fseek(fp, 0, SEEK_SET);
            if (size > 0 && size <= (64L << 20)) {
                data.resize(static_cast<size_t>(size));
                data.resize(fread(data.data(), 1, data.size(), fp));
            }
            fclose(fp);
        }
        if (!fontfile::read(data.data(), data.size(), &names)) {
            vhLog("createFont: %s is not a TrueType or OpenType font (or over 64 MB)", utf8);
            return -1;
        }
        // A file's own weight and style unless asked otherwise: Roboto-Medium.ttf is weight 500 as it is.
        f.weight = weight ? fontWeight(weight) : names.weight;
        f.italic = italic || names.italic;
    } else {
        f.family = given;
        f.weight = fontWeight(weight);
        f.italic = italic != FALSE;
    }
    std::wstring key = isFile ? path : given;
    std::transform(key.begin(), key.end(), key.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    key += L"|" + std::to_wstring(f.weight) + (f.italic ? L"|i" : L"|");
    f.key = key;

    std::lock_guard<std::mutex> lock(g_fontLock);
    for (size_t i = 0; i < g_ownFonts.size(); ++i)
        if (g_ownFonts[i].key == key) return kOwnFontBase + static_cast<int>(i);
    if (g_ownFonts.size() >= static_cast<size_t>(kOwnFontMax)) {
        vhLog("createFont: %s: already %d fonts made, the most there can be", utf8, kOwnFontMax);
        return -1;
    }
    IDWriteFactory* dw = sharedDWrite();
    if (isFile) {
        // DirectWrite: the family in the file's own collection. GDI: the file added for this process only.
        if (IDWriteFontCollection* coll = collectionFor(dw, f)) {
            IDWriteFontFamily* fam = nullptr;
            if (SUCCEEDED(coll->GetFontFamily(0, &fam))) {
                f.family = familyName(fam);
                fam->Release();
            }
        }
        if (AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) > 0)
            f.gdiFamily.assign(names.family.begin(), names.family.end());
        if (f.family.empty() && f.gdiFamily.empty()) {
            vhLog("createFont: %s: neither DirectWrite nor GDI can read it", utf8);
            return -1;
        }
    } else {
        // An installed family: one that DirectWrite or GDI has.
        bool found = false;
        IDWriteFontCollection* sys = nullptr;
        if (dw && SUCCEEDED(dw->GetSystemFontCollection(&sys, FALSE))) {
            UINT32 index = 0;
            BOOL exists = FALSE;
            found = SUCCEEDED(sys->FindFamilyName(f.family.c_str(), &index, &exists)) && exists;
            sys->Release();
        }
        LOGFONTW lf{};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy_s(lf.lfFaceName, f.family.c_str(), _TRUNCATE);
        HDC dc = GetDC(nullptr);
        bool gdi = false;
        EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) -> int {
            *reinterpret_cast<bool*>(p) = true;
            return 0;
        }, reinterpret_cast<LPARAM>(&gdi), 0);
        ReleaseDC(nullptr, dc);
        if (gdi) f.gdiFamily = f.family;
        if (!found && gdi && dw) {
            // A name GDI knows that DirectWrite files under another family: "Arial Black" is Arial at weight 900,
            // "Arial Narrow" Arial condensed. GDI's choice for that name, weight and italic says which face it is.
            IDWriteGdiInterop* interop = nullptr;
            IDWriteFont* face = nullptr;
            IDWriteFontFamily* fam = nullptr;
            lf.lfHeight = -16;
            lf.lfWeight = f.weight;
            lf.lfItalic = f.italic ? TRUE : FALSE;
            if (SUCCEEDED(dw->GetGdiInterop(&interop)) && SUCCEEDED(interop->CreateFontFromLOGFONT(&lf, &face)) &&
                SUCCEEDED(face->GetFontFamily(&fam))) {
                const std::wstring name = familyName(fam);
                if (!name.empty()) {
                    f.family = name;
                    f.weight = face->GetWeight();
                    f.stretch = face->GetStretch();
                    f.italic = f.italic || face->GetStyle() != DWRITE_FONT_STYLE_NORMAL;
                    found = true;
                }
            }
            if (fam) fam->Release();
            if (face) face->Release();
            if (interop) interop->Release();
        }
        if (!found && !gdi) {
            vhLog("createFont: no font file or installed family %s", utf8);
            return -1;
        }
    }
    g_ownFonts.push_back(std::move(f));
    const int number = kOwnFontBase + static_cast<int>(g_ownFonts.size() - 1);
    vhLog("createFont: %s is font %d", utf8, number);
    return number;
}

VH_API float getTextWidthFont(const char* utf8, float size, int font) {
    HWND owner = g_owner.load();
    RECT cr;
    if (!utf8 || !owner || !GetClientRect(owner, &cr) || cr.right <= 0 || cr.bottom <= 0) return 0;
    return textWidthPx(wide(utf8), size, cr.bottom, g_softText.load(), fontKnown(font) ? font : 0) / cr.right;
}

VH_API void drawPoly(const float* xy, int n, uint32_t rgba) {
    if (!xy || n < 3 || n > 64 || (rgba & 0xFF) == 0) return;
    if (!std::all_of(xy, xy + 2 * n, usable)) return;
    Item it{POLY_, 0, 0, 0, 0, rgba, 0, {}};
    it.pts.assign(xy, xy + 2 * n);
    build(std::move(it));
}

VH_API void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) {
    if ((rgba & 0xFF) == 0 || !allFinite({x1, y1, x2, y2, width})) return;
    Item it{LINE_, 0, 0, width, 0, rgba, 0, {}};
    it.pts = {x1, y1, x2, y2};
    build(std::move(it));
}

VH_API void beginMask(const uint8_t* alpha, int w, int h) {
    Item it{MASK_ON_, 0, 0, 0, 0, 0, 0, {}};
    if (alpha && w >= 1 && h >= 1 && w <= 512 && h <= 512) {
        it.align = w;
        it.font = h;
        it.mask.assign(alpha, alpha + static_cast<size_t>(w) * h);
    }  // else a marker that masks nothing, so its endMask doesn't close an outer mask
    build(std::move(it));
}

VH_API void endMask() { build({MASK_OFF_, 0, 0, 0, 0, 0, 0, {}}); }

VH_API void drawGradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float radius,
                         float line) {
    if (!allFinite({x, y, w, h, radius, line}) || !(w > 0) || !(h > 0) || (!(from & 0xFF) && !(to & 0xFF))) return;
    Item it{GRAD_, x, y, w, h, from, static_cast<int>(to), {}};
    it.font = across ? 1 : 0;
    it.pts = {std::max(0.f, radius), std::max(0.f, line)};
    build(std::move(it));
}

VH_API void clipBegin(float x, float y, float w, float h) {
    if (!allFinite({x, y, w, h})) return;
    build({CLIP_ON_, x, y, std::max(0.f, w), std::max(0.f, h), 0, 0, {}});
}
VH_API void clipEnd() { build({CLIP_OFF_, 0, 0, 0, 0, 0, 0, {}}); }

// The frame of an animated GIF that is up now: it started playing the first time it was drawn after it was decoded (until
// then, frame 0). 0 for any other picture.
static int playingFrame(int texture) {
    if (!g_anyAnimation.load(std::memory_order_relaxed)) return 0;
    std::lock_guard<std::mutex> lock(g_texLock);
    if (texture < 0 || texture >= static_cast<int>(g_textures.size())) return 0;
    Texture& t = g_textures[texture];
    if (!t.info || t.info->frames() < 2) return 0;
    const ULONGLONG now = GetTickCount64();
    if (!t.start) t.start = now;
    return anim::frameAt(*t.info, now - t.start);
}

VH_API void drawImageAdd(int texture, float x, float y, float w, float h, uint32_t tint) {
    if (texture < 0 || (tint & 0xFF) == 0 || (tint & 0xFFFFFF00) == 0 || !allFinite({x, y, w, h}) || !(w > 0) ||
        !(h > 0))
        return;
    Item it{ADD_, x, y, w, h, tint, texture, {}};
    it.font = playingFrame(texture);
    build(std::move(it));
}

VH_API void preloadTextures(const int* ids, int n) {
    if (!ids || n <= 0) return;
    std::lock_guard<std::mutex> lock(g_texLock);
    if (g_preloadStop) return;  // being stopped (a reload)
    bool queued = false;
    for (int i = 0; i < n && g_preloadQueue.size() < kDecodedMax; ++i) {
        const int id = ids[i];
        if (id < 0 || id >= static_cast<int>(g_textures.size())) continue;
        Texture& t = g_textures[id];
        if (t.bitmap || t.cpu || t.failed || t.loading) continue;
        t.loading = true;
        g_preloadQueue.push_back(id);
        queued = true;
    }
    if (!queued) return;
    if (!g_preloadThread) g_preloadThread = CreateThread(nullptr, 0, preloadThread, nullptr, 0, nullptr);
    if (!g_preloadThread) {  // no worker: they decode when drawn, as without a preload
        for (int id : g_preloadQueue) g_textures[id].loading = false;
        g_preloadQueue.clear();
        return;
    }
    g_preloadCv.notify_one();
}

VH_API void releaseTexture(int texture) {
    std::lock_guard<std::mutex> lock(g_texLock);
    if (texture >= 0 && texture < static_cast<int>(g_textures.size())) g_textures[texture].drop = true;
}

VH_API float getTextWidth(const char* utf8, float size) {
    HWND owner = g_owner.load();
    RECT cr;
    if (!utf8 || !owner || !GetClientRect(owner, &cr) || cr.right <= 0 || cr.bottom <= 0) return 0;
    return textWidthPx(wide(utf8), size, cr.bottom, g_softText.load()) / cr.right;
}

VH_API int createTexture(const char* utf8Path) {
    if (!utf8Path) return -1;
    if (gamepic::isRequest(utf8Path)) {
        gamepic::Request r;
        if (!gamepic::parse(utf8Path, r)) return -1;
        auto state = g_gameStore.load();
        if (state == StoreState::Idle && g_gameStore.compare_exchange_strong(state, StoreState::Requested)) {
            if (g_wake) SetEvent(g_wake);
            return -2;  // pending: ViceMenu asks again on its next draw
        }
        if (state == StoreState::Requested) return -2;
        if (state != StoreState::Ready || !ttpf::has(r.key)) {
            if (r.raw) {  // said once a name: a plugin may ask every frame
                static std::set<std::string> told;
                std::lock_guard<std::mutex> lock(g_texLock);
                if (told.insert(utf8Path).second)
                    vhLog("createTexture: %s: %s", utf8Path, state != StoreState::Ready ? "the game's UI store isn't open (see the previews line)" : "no picture of that name in the game's UI store");
            }
            return -1;
        }
        const auto name = wide(utf8Path);
        std::lock_guard<std::mutex> lock(g_texLock);
        if (auto it = g_texIds.find(name); it != g_texIds.end())
            return g_textures[it->second].failed ? -1 : it->second;
        g_textures.push_back({{}, r});
        return g_texIds[name] = static_cast<int>(g_textures.size() - 1);
    }
    std::wstring p = wide(utf8Path);
    bool relative = p.size() < 2 || (p[1] != L':' && p[0] != L'\\' && p[0] != L'/');
    if (relative) p = vhDir() + L"\\" + p;
    if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
        vhLog("createTexture: no file %s", utf8Path);
        return -1;
    }
    std::lock_guard<std::mutex> lock(g_texLock);
    if (auto it = g_texIds.find(p); it != g_texIds.end()) return it->second;
    g_textures.push_back({p});
    return g_texIds[p] = static_cast<int>(g_textures.size() - 1);
}

// Pixels from memory (premultiplied BGRA, 0xAARRGGBB as a uint32, row after row): a picture a plugin made or read
// itself, with no file written. Copied; the same rules as createTexture after that.
VH_API int createTextureFromPixels(const uint32_t* bgra, int width, int height) {
    if (!bgra || width <= 0 || height <= 0 || width > 8192 || height > 8192) return -1;
    auto px = std::make_shared<const std::vector<uint32_t>>(bgra, bgra + static_cast<size_t>(width) * height);
    std::lock_guard<std::mutex> lock(g_texLock);
    Texture t;
    t.pixels = std::move(px);
    t.pw = width, t.ph = height;
    g_textures.push_back(std::move(t));
    return static_cast<int>(g_textures.size() - 1);
}
// New pixels for a texture createTextureFromPixels made (any size): drawn from the next frame on. FALSE for an id
// that isn't one of those.
VH_API BOOL setTexturePixels(int texture, const uint32_t* bgra, int width, int height) {
    if (!bgra || width <= 0 || height <= 0 || width > 8192 || height > 8192) return FALSE;
    auto px = std::make_shared<const std::vector<uint32_t>>(bgra, bgra + static_cast<size_t>(width) * height);
    std::lock_guard<std::mutex> lock(g_texLock);
    if (texture < 0 || texture >= static_cast<int>(g_textures.size()) || !g_textures[texture].pixels) return FALSE;
    Texture& t = g_textures[texture];
    t.pixels = std::move(px);
    t.pw = width, t.ph = height;
    ++t.version;
    return TRUE;
}

VH_API void drawImage(int texture, float x, float y, float w, float h, float opacity) {
    auto a = static_cast<uint32_t>(std::clamp(opacity, 0.f, 1.f) * 255.f + 0.5f);
    if (texture < 0 || a == 0) return;
    Item it{IMAGE_, x, y, w, h, a, texture, {}};
    it.font = playingFrame(texture);
    build(std::move(it));
}

VH_API void drawImagePart(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, float opacity) {
    auto a = static_cast<uint32_t>(std::clamp(opacity, 0.f, 1.f) * 255.f + 0.5f);
    if (texture < 0 || a == 0 || !allFinite({sx, sy, sw, sh, x, y, w, h}) || !(sw > 0 && sh > 0) || sx < 0 || sy < 0) return;
    Item it{IMAGE_, x, y, w, h, a, texture, {}};
    it.font = playingFrame(texture);
    it.pts = {sx, sy, sw, sh};
    build(std::move(it));
}

// drawImagePartSdf (W17): part of a distance field picture (gameAtlasSdf's), made sharp at the size it is drawn. The
// overlay turns the field into coverage on the CPU, once per part, size and colour: each pixel samples the field
// bilinearly and takes a smooth step one pixel wide around its middle (0.5), tinted with RGBA. The result is an ordinary
// picture drawn as drawImage draws one, so the Direct2D and the software path both draw it. Kept for reuse, the least
// used ones let go past 32 MiB or 512 parts (their texture ids taken again).
namespace {
struct SdfKey {
    int texture;
    float sx, sy, sw, sh;
    int pw, ph;
    uint32_t rgba;
    float spread;
    bool operator<(const SdfKey& o) const {
        return std::tie(texture, sx, sy, sw, sh, pw, ph, rgba, spread) < std::tie(o.texture, o.sx, o.sy, o.sw, o.sh, o.pw, o.ph, o.rgba, o.spread);
    }
};
struct SdfMade { int texture; size_t bytes; uint64_t used; };
std::mutex g_sdfLock;
std::map<SdfKey, SdfMade> g_sdfMade;
std::vector<int> g_sdfFree;  // texture ids of parts let go, to be filled again
size_t g_sdfBytes = 0;
uint64_t g_sdfTick = 0;
constexpr size_t kSdfMaxBytes = size_t(32) << 20, kSdfMaxParts = 512;

std::vector<uint32_t> sdfCoverage(const std::vector<uint32_t>& src, int tw, int th, const SdfKey& k) {
    std::vector<uint32_t> out(static_cast<size_t>(k.pw) * k.ph, 0);
    const float ux = k.sw / k.pw, uy = k.sh / k.ph;
    // one output pixel spans U source pixels, and the field changes by 1 / (2 spread) a source pixel
    const float step = std::max(ux, uy) / (2.f * k.spread);
    const float r = float(k.rgba >> 24), g = float((k.rgba >> 16) & 255), b = float((k.rgba >> 8) & 255), a = float(k.rgba & 255) / 255.f;
    const float x0 = std::max(0.f, k.sx), y0 = std::max(0.f, k.sy);
    const float x1 = std::min(float(tw - 1), k.sx + k.sw - 1), y1 = std::min(float(th - 1), k.sy + k.sh - 1);
    auto field = [&](int x, int y) { return float(src[static_cast<size_t>(y) * tw + x] >> 24) / 255.f; };
    for (int j = 0; j < k.ph; j++)
        for (int i = 0; i < k.pw; i++) {
            const float fx = std::clamp(k.sx + (i + 0.5f) * ux - 0.5f, x0, x1), fy = std::clamp(k.sy + (j + 0.5f) * uy - 0.5f, y0, y1);
            const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
            const int ix1 = std::min(ix + 1, tw - 1), iy1 = std::min(iy + 1, th - 1);
            const float tx = fx - ix, ty = fy - iy;
            const float f = (field(ix, iy) * (1 - tx) + field(ix1, iy) * tx) * (1 - ty) + (field(ix, iy1) * (1 - tx) + field(ix1, iy1) * tx) * ty;
            float c = std::clamp((f - 0.5f) / step + 0.5f, 0.f, 1.f);
            c = c * c * (3 - 2 * c);
            const float al = c * a;
            if (al <= 0) continue;
            auto ch = [&](float v) { return static_cast<uint32_t>(std::lround(v * al)) & 255; };
            out[static_cast<size_t>(j) * k.pw + i] = ch(255.f) << 24 | ch(r) << 16 | ch(g) << 8 | ch(b);
        }
    return out;
}
}  // namespace

VH_API void drawImagePartSdf(int texture, float sx, float sy, float sw, float sh, float x, float y, float w, float h, uint32_t rgba, float spread) {
    if (texture < 0 || !(rgba & 255) || !allFinite({sx, sy, sw, sh, x, y, w, h, spread}) || !(sw > 0 && sh > 0 && w > 0 && h > 0 && spread > 0)) return;
    float W = 0, H = 0;
    if (!overlayClientSize(&W, &H)) return;
    SdfKey k{texture, sx, sy, sw, sh, std::clamp(static_cast<int>(std::lround(w * W)), 1, 2048),
             std::clamp(static_cast<int>(std::lround(h * H)), 1, 2048), rgba, spread};
    int made = -1;
    {
        std::lock_guard<std::mutex> lock(g_sdfLock);
        if (auto it = g_sdfMade.find(k); it != g_sdfMade.end()) it->second.used = ++g_sdfTick, made = it->second.texture;
    }
    if (made < 0) {
        std::shared_ptr<const std::vector<uint32_t>> src;
        int tw = 0, th = 0;
        {
            std::lock_guard<std::mutex> lock(g_texLock);
            if (texture >= static_cast<int>(g_textures.size()) || !g_textures[texture].pixels) return;  // a picture from pixels only
            src = g_textures[texture].pixels, tw = g_textures[texture].pw, th = g_textures[texture].ph;
        }
        const std::vector<uint32_t> px = sdfCoverage(*src, tw, th, k);
        const size_t bytes = px.size() * 4;
        int reuse = -1;
        {
            std::lock_guard<std::mutex> lock(g_sdfLock);
            while (!g_sdfMade.empty() && (g_sdfBytes + bytes > kSdfMaxBytes || g_sdfMade.size() >= kSdfMaxParts)) {
                auto oldest = std::min_element(g_sdfMade.begin(), g_sdfMade.end(), [](auto& a, auto& b) { return a.second.used < b.second.used; });
                g_sdfBytes -= oldest->second.bytes;
                g_sdfFree.push_back(oldest->second.texture);
                g_sdfMade.erase(oldest);
            }
            if (!g_sdfFree.empty()) reuse = g_sdfFree.back(), g_sdfFree.pop_back();
        }
        made = reuse >= 0 && setTexturePixels(reuse, px.data(), k.pw, k.ph) ? reuse : createTextureFromPixels(px.data(), k.pw, k.ph);
        if (made < 0) return;
        std::lock_guard<std::mutex> lock(g_sdfLock);
        g_sdfMade[k] = {made, bytes, ++g_sdfTick};
        g_sdfBytes += bytes;
    }
    drawImage(made, x, y, w, h, 1.f);
}

VH_API void drawImageFrame(int texture, int frame, float x, float y, float w, float h, float opacity) {
    auto a = static_cast<uint32_t>(std::clamp(opacity, 0.f, 1.f) * 255.f + 0.5f);
    if (texture < 0 || a == 0 || frame < 0 || !allFinite({x, y, w, h})) return;
    Item it{IMAGE_, x, y, w, h, a, texture, {}};
    it.font = frame;  // past the last frame: counted round from the first (painting takes it modulo the frames)
    build(std::move(it));
}

VH_API BOOL getImageInfo(int texture, int* width, int* height, int* frames, int* durationMs) {
    std::shared_ptr<const anim::Info> info;
    std::wstring path;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (texture < 0 || texture >= static_cast<int>(g_textures.size())) return FALSE;
        const Texture& t = g_textures[texture];
        info = t.info;
        int w = 0, h = 0;
        if (!info && t.game.raw && !t.failed && ttpf::size(t.game.key, &w, &h)) {  // game-picture: its size from the index
            while (w > 2048 || h > 2048) w /= 2, h /= 2;  // as gamepic::decode halves it
            if (width) *width = w;
            if (height) *height = h;
            if (frames) *frames = 1;
            if (durationMs) *durationMs = 0;
            return TRUE;
        }
        if (!info && (t.failed || t.game.key)) return FALSE;  // a game picture: known once drawn
        path = t.path;
    }
    if (!info) {
        // Read from the file now: its header and, for a GIF, each frame's delay (no pixels).
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IWICImagingFactory* wic = nullptr;
        anim::Info read;
        bool ok = false;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) {
            ok = decodeAnimation(wic, path, &read, nullptr);
            IWICBitmapDecoder* dec = nullptr;
            IWICBitmapFrameDecode* fr = nullptr;
            UINT w = 0, h = 0;
            if (!ok && SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                                WICDecodeMetadataCacheOnDemand, &dec)) &&
                SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(fr->GetSize(&w, &h)) && w && h) {
                read = *stillInfo(static_cast<int>(w), static_cast<int>(h));
                ok = true;
            }
            if (fr) fr->Release();
            if (dec) dec->Release();
            wic->Release();
        }
        if (SUCCEEDED(com)) CoUninitialize();
        if (!ok) return FALSE;
        std::lock_guard<std::mutex> lock(g_texLock);
        Texture& t = g_textures[texture];
        if (!t.info) t.info = std::make_shared<const anim::Info>(std::move(read));
        if (t.info->frames() > 1) g_anyAnimation = true;
        info = t.info;
    }
    if (width) *width = info->w;
    if (height) *height = info->h;
    if (frames) *frames = info->frames();
    if (durationMs) *durationMs = static_cast<int>(std::min<long long>(info->duration(), INT_MAX));
    return TRUE;
}

VH_API void showNotification(const char* utf8) {
    if (!utf8 || !*utf8) return;
    std::lock_guard<std::mutex> lock(g_toastLock);
    // Once every toast has started, a new one pushes out the oldest. While some wait (sent before the game's first
    // frame, while the player is in another window, or in a burst), it queues behind them, so none is dropped unseen
    // (up to 16).
    if (g_toasts.size() >= kToastsQueued || (g_toasts.size() >= kToastsShown && g_toasts.back().until))
        g_toasts.erase(g_toasts.begin());
    g_toasts.push_back({wide(utf8), 0});
}

// A window of the game's process is in front, or the game is in plain view with another program in front (Discord on
// another monitor). Pads count then; keyboard keys go to the program in front. Worked out at most every 100 ms.
bool overlayGameInView() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (fg && pid == GetCurrentProcessId()) return true;
    std::lock_guard<std::mutex> lock(g_viewLock);
    const ULONGLONG now = GetTickCount64();
    if (now - g_viewAt >= 100) {
        const bool was = g_view;
        const HWND game = biggestOwnWindow();
        g_view = game && inPlainView(game);
        g_viewAt = now;
        if (g_view != was)
            vhLog(g_view ? "focus: another program is in front, but the game is in plain view: pads still reach plugins"
                         : "focus: another program covers the game or it's minimized: a player's own pad waits until the game is in view; "
                           "pipe presses still pass");
    }
    return g_view;
}

// The console's view line, for test scripts: where the game stands for pads now, and which program is in its way.
std::string overlayViewText() {
    auto who = [](HWND h) {
        if (!h) return std::string("nothing");
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t path[MAX_PATH] = L"?";
        DWORD n = MAX_PATH;
        if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            if (!QueryFullProcessImageNameW(p, 0, path, &n)) wcscpy_s(path, L"?");
            CloseHandle(p);
        }
        const wchar_t* name = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
        char out[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, name, -1, out, sizeof(out), nullptr, nullptr);
        return std::string(out);
    };
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    if (fg && pid == GetCurrentProcessId()) return "view: the game is in front (pads reach it)";
    const HWND game = biggestOwnWindow();
    if (!game) return "view: no game window";
    if (IsIconic(game)) return "view: covered: the game is minimized (a player's own pad waits until the game is in view; pipe presses still pass)";
    if (inPlainView(game)) return "view: in plain view, " + who(fg) + " in front (pads reach it)";
    return "view: covered: " + who(g_coveredBy) + " covers the game (a player's own pad waits until the game is in view; pipe presses still pass)";
}


// ---- Styled text (B28) -----------------------------------------------------------------------------
// drawTextStyled and drawGameText make the text with its style into a picture once, on the calling thread, and draw it
// as drawImage draws one, so Direct2D and the software path show the same. The text's coverage comes from DirectWrite
// (a Direct2D DC render target on a DIB; GDI where the overlay draws in software) or from the game atlas' distance
// field. The outline, shadow and gradient are then worked out on the CPU from that coverage. Pictures are kept for
// reuse as the SDF parts are: the least used go past 32 MiB or 512 of them, and their texture ids are taken again.
namespace {
std::mutex g_styleLock;
std::vector<VhTextStyle> g_styles;
constexpr int kStylesMax = 256;
constexpr float kOutlineMaxPx = 16, kBlurMaxPx = 32;

bool styleOf(int id, VhTextStyle* out) {
    std::lock_guard<std::mutex> lock(g_styleLock);
    if (id < 0 || id >= static_cast<int>(g_styles.size())) return false;
    *out = g_styles[id];
    return true;
}

// The text's coverage, 0..255, in a picture W x H; (left, top) is where its top left goes from the anchor (the box's
// top left, or the point x, y for no box), and inkTop..inkBottom the rows its lines span (for the gradient).
struct Cover {
    int w = 0, h = 0;
    std::vector<uint8_t> a;
    float left = 0, top = 0, inkTop = 0, inkBottom = 0;
};

// The pixels around the text the style's effects reach.
int effectPad(const VhTextStyle& st, int H) {
    const float o = std::clamp(st.outline * H, 0.f, kOutlineMaxPx), b = std::clamp(st.shadowBlur * H, 0.f, kBlurMaxPx);
    const float s = (st.shadowRgba & 255) ? std::max(std::abs(st.shadowX), std::abs(st.shadowY)) * H : 0;
    return static_cast<int>(std::ceil(o + 2 * b + std::min(s, 256.f))) + 2;
}

// DirectWrite: the layout, styled. Null on failure.
IDWriteTextLayout* styledLayout(IDWriteFactory* dw, const std::wstring& s, const VhTextStyle& st, float px, float boxW) {
    IDWriteTextFormat* fmt = textFormat(dw, px, fontKnown(st.font) ? st.font : 0);
    if (!fmt) return nullptr;
    fmt->SetWordWrapping(boxW > 0 && st.fit != VH_TEXT_ONE_LINE ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    IDWriteTextLayout* lay = nullptr;
    const HRESULT hr = dw->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), fmt, boxW > 0 ? boxW : 1e5f, 1e5f, &lay);
    fmt->Release();
    if (FAILED(hr)) return nullptr;
    const DWRITE_TEXT_RANGE all{0, static_cast<UINT32>(s.size())};
    IDWriteTextLayout1* lay1 = nullptr;
    if (st.tracking != 0 && SUCCEEDED(lay->QueryInterface(__uuidof(IDWriteTextLayout1), reinterpret_cast<void**>(&lay1)))) {
        lay1->SetCharacterSpacing(0, st.tracking * px, 0, all);
        lay1->Release();
    }
    IDWriteTypography* typo = nullptr;
    if (st.noKerning && SUCCEEDED(dw->CreateTypography(&typo))) {
        typo->AddFontFeature({DWRITE_FONT_FEATURE_TAG_KERNING, 0});
        lay->SetTypography(typo, all);
        typo->Release();
    }
    if (st.lineSpacing > 0 && st.lineSpacing != 1) {
        DWRITE_LINE_METRICS lm{};
        UINT32 n = 0;
        lay->GetLineMetrics(&lm, 1, &n);
        if (lm.height > 0) lay->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, lm.height * st.lineSpacing, lm.baseline * st.lineSpacing);
    }
    return lay;
}

// Coverage through DirectWrite and Direct2D (white text on a clear premultiplied DIB: alpha is coverage).
bool coverDWrite(const std::wstring& s, const VhTextStyle& st, float boxW, float boxH, int H, Cover* c) {
    static std::mutex lock;
    static ID2D1Factory* d2d = nullptr;
    static ID2D1DCRenderTarget* rt = nullptr;
    static ID2D1SolidColorBrush* white = nullptr;
    static HDC dc = nullptr;
    std::lock_guard<std::mutex> hold(lock);
    IDWriteFactory* dw = sharedDWrite();
    if (!dw) return false;
    if (!rt) {
        if (!d2d && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d))) return false;
        const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(d2d->CreateDCRenderTarget(&props, &rt))) return false;
        if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &white))) return rt->Release(), rt = nullptr, false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        dc = CreateCompatibleDC(nullptr);
    }
    float px = textPx(st.textSize, H);
    IDWriteTextLayout* lay = nullptr;
    DWRITE_TEXT_METRICS m{};
    for (int tries = 0;; tries++) {
        lay = styledLayout(dw, s, st, px, boxW);
        if (!lay) return false;
        if (FAILED(lay->GetMetrics(&m))) return lay->Release(), false;
        const bool over = m.widthIncludingTrailingWhitespace > boxW + 0.5f || (boxH > 0 && m.height > boxH + 0.5f);
        if (st.fit != VH_TEXT_SHRINK || boxW <= 0 || !over || px <= 6 || tries >= 40) break;
        lay->Release();
        px = std::max(6.f, px * 0.93f);
    }
    // No box: as wide as the text, aligned on the anchor as drawText aligns it
    const float width = boxW > 0 ? boxW : m.widthIncludingTrailingWhitespace;
    float anchorX = 0;
    if (boxW <= 0) anchorX = st.align == 1 ? -width / 2 : st.align == 2 ? -width : 0;
    lay->SetMaxWidth(std::max(width, 1.f));
    lay->SetMaxHeight(std::max(m.height, 1.f));
    lay->SetTextAlignment(st.align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER : st.align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
    DWRITE_OVERHANG_METRICS o{};
    lay->GetOverhangMetrics(&o);
    const int pad = effectPad(st, H) + 2 + static_cast<int>(px * 0.05f);
    const float l = std::min(0.f, -o.left), t = std::min(0.f, -o.top), r = std::max(width, width + o.right),
                b = std::max(m.height, m.height + o.bottom);
    c->w = static_cast<int>(std::ceil(r - l)) + 2 * pad, c->h = static_cast<int>(std::ceil(b - t)) + 2 * pad;
    if (c->w > 4096 || c->h > 4096) return lay->Release(), false;
    c->left = anchorX + std::floor(l) - pad, c->top = std::floor(t) - pad;
    c->inkTop = -c->top, c->inkBottom = m.height - c->top;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c->w, -c->h, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (dib) {
        HGDIOBJ old = SelectObject(dc, dib);
        const RECT rc{0, 0, c->w, c->h};
        if (SUCCEEDED(rt->BindDC(dc, &rc))) {
            rt->BeginDraw();
            rt->Clear(D2D1::ColorF(0, 0, 0, 0));
            rt->DrawTextLayout(D2D1::Point2F(-c->left + anchorX, -c->top), lay, white);
            ok = SUCCEEDED(rt->EndDraw());
        }
        GdiFlush();
        if (ok) {
            c->a.resize(static_cast<size_t>(c->w) * c->h);
            const uint32_t* p = static_cast<const uint32_t*>(bits);
            for (size_t i = 0; i < c->a.size(); i++) c->a[i] = static_cast<uint8_t>(p[i] >> 24);
        }
        SelectObject(dc, old);
        DeleteObject(dib);
    }
    lay->Release();
    return ok;
}

// Coverage through GDI, where the overlay draws in software: no kerning or line spacing there.
bool coverGdi(const std::wstring& s, const VhTextStyle& st, float boxW, float boxH, int H, Cover* c) {
    static std::mutex lock;
    static Soft gdi;
    std::lock_guard<std::mutex> hold(lock);
    if (!gdi.dc) gdi.dc = CreateCompatibleDC(nullptr);
    UINT flags = DT_NOPREFIX | DT_EXPANDTABS | (st.align == 1 ? DT_CENTER : st.align == 2 ? DT_RIGHT : DT_LEFT);
    if (boxW > 0 && st.fit != VH_TEXT_ONE_LINE) flags |= DT_WORDBREAK;
    float px = textPx(st.textSize, H);
    RECT rc{};
    for (int tries = 0;; tries++) {
        SelectObject(gdi.dc, softFont(gdi, static_cast<int>(px + 0.5f), fontKnown(st.font) ? st.font : 0));
        SetTextCharacterExtra(gdi.dc, static_cast<int>(std::lround(st.tracking * px)));
        rc = {0, 0, boxW > 0 ? static_cast<LONG>(boxW) : 100000, 0};
        DrawTextW(gdi.dc, s.c_str(), static_cast<int>(s.size()), &rc, flags | DT_CALCRECT);
        const bool over = rc.right > boxW + 0.5f || (boxH > 0 && rc.bottom > boxH + 0.5f);
        if (st.fit != VH_TEXT_SHRINK || boxW <= 0 || !over || px <= 6 || tries >= 40) break;
        px = std::max(6.f, px * 0.93f);
    }
    const int width = boxW > 0 ? static_cast<int>(boxW) : rc.right, height = rc.bottom;
    const int pad = effectPad(st, H) + 2 + static_cast<int>(px * 0.2f);
    c->w = width + 2 * pad, c->h = height + 2 * pad;
    if (c->w > 4096 || c->h > 4096 || width <= 0 || height <= 0) return false;
    const float anchorX = boxW > 0 ? 0.f : st.align == 1 ? -width / 2.f : st.align == 2 ? -float(width) : 0.f;
    c->left = std::floor(anchorX) - pad, c->top = -float(pad);
    c->inkTop = float(pad), c->inkBottom = float(pad + height);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c->w, -c->h, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(gdi.dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) return false;
    HGDIOBJ old = SelectObject(gdi.dc, dib);
    memset(bits, 0, static_cast<size_t>(c->w) * c->h * 4);
    SetBkMode(gdi.dc, TRANSPARENT);
    SetTextColor(gdi.dc, RGB(255, 255, 255));
    RECT box{pad, pad, pad + width, pad + height};
    DrawTextW(gdi.dc, s.c_str(), static_cast<int>(s.size()), &box, flags);
    GdiFlush();
    c->a.resize(static_cast<size_t>(c->w) * c->h);
    const uint32_t* p = static_cast<const uint32_t*>(bits);
    for (size_t i = 0; i < c->a.size(); i++)
        c->a[i] = static_cast<uint8_t>(std::max({p[i] & 255, (p[i] >> 8) & 255, (p[i] >> 16) & 255}));
    SelectObject(gdi.dc, old);
    DeleteObject(dib);
    return true;
}

// Coverage from one of the game's fonts: the glyphs of its distance field atlas (gameAtlasSdf), laid out in lines and
// wrapped at spaces. 0: the atlas isn't ready yet; -1: failed.
int coverGame(const std::string& font, const std::wstring& s, const VhTextStyle& st, float boxW, float boxH, int H, Cover* c) {
    int tex = -1, tw = 0, th = 0;
    float em = 0, spread = 0;
    const int state = gameAtlasSdf(font.c_str(), &tex, &tw, &th, &em, &spread);
    if (state != 1 || em <= 0 || spread <= 0) return state;
    std::shared_ptr<const std::vector<uint32_t>> field;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        if (tex < 0 || tex >= static_cast<int>(g_textures.size()) || !g_textures[tex].pixels) return -1;
        field = g_textures[tex].pixels, tw = g_textures[tex].pw, th = g_textures[tex].ph;
    }
    // The font's ascent and descent from the default atlas when it's made, else a usual 0.8 and 0.25 of the em
    float ascent = 0.8f, descent = 0.25f;
    {
        char name[64];
        float a = 0, d = 0;
        int ignored;
        float atlasEm = 0;
        if (gameAtlas(&ignored, &ignored, &ignored, &atlasEm) == 1 && atlasEm > 0)
            for (int i = 0; gameAtlasFont(i, name, sizeof name, &a, &d); i++)
                if (!_stricmp(name, font.c_str()) && a > 0) {
                    ascent = a / atlasEm, descent = d / atlasEm;
                    break;
                }
    }
    struct Glyph { VhAtlasPlace p; float x; int line; };
    std::vector<Glyph> glyphs;
    std::vector<float> lineW;
    float px = textPx(st.textSize, H), lineH = 0;
    // UTF-16 to code points
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < s.size(); i++) {
        uint32_t cp = s[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
            cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
        cps.push_back(cp);
    }
    for (int tries = 0;; tries++) {
        glyphs.clear(), lineW.assign(1, 0.f);
        const float k = px / em, track = st.tracking * px;
        lineH = (ascent + descent) * px * (st.lineSpacing > 0 ? st.lineSpacing : 1);
        float pen = 0;
        int line = 0;
        size_t wordStart = 0;  // the first glyph of the word being laid out
        float wordPen = 0, breakW = 0;  // where that word starts on its line, and the line's width before its space
        const bool wrap = boxW > 0 && st.fit != VH_TEXT_ONE_LINE;
        for (uint32_t cp : cps) {
            if (cp == '\n') {
                lineW[line] = pen, lineW.push_back(0), ++line, pen = 0, wordStart = glyphs.size(), wordPen = breakW = 0;
                continue;
            }
            VhAtlasPlace p{};
            const bool have = gameAtlasSdfGlyph(font.c_str(), font.c_str(), cp, &p) != FALSE;
            const float adv = (have ? p.advance * k : px * 0.5f) + track;
            if (cp == ' ') {
                breakW = pen, pen += adv, wordStart = glyphs.size(), wordPen = pen;
                continue;
            }
            if (wrap && pen + adv > boxW && wordPen > 0) {
                // the word moves to a new line
                const float shift = wordPen;
                lineW[line] = breakW;
                for (size_t g = wordStart; g < glyphs.size(); g++) glyphs[g].x -= shift, glyphs[g].line = line + 1;
                lineW.push_back(0), ++line, pen -= shift, wordPen = 0;
            }
            if (have) glyphs.push_back({p, pen, line});
            pen += adv;
        }
        lineW[line] = pen;
        float widest = 0;
        for (float w : lineW) widest = std::max(widest, w);
        const bool over = widest > boxW + 0.5f || (boxH > 0 && lineH * lineW.size() > boxH + 0.5f);
        if (st.fit != VH_TEXT_SHRINK || boxW <= 0 || !over || px <= 6 || tries >= 40) break;
        px = std::max(6.f, px * 0.93f);
    }
    float widest = 0;
    for (float w : lineW) widest = std::max(widest, w);
    const float width = boxW > 0 ? boxW : widest, height = lineH * lineW.size();
    const float anchorX = boxW > 0 ? 0.f : st.align == 1 ? -width / 2 : st.align == 2 ? -width : 0.f;
    const float k = px / em, reach = spread * k;
    const int pad = effectPad(st, H) + 2 + static_cast<int>(std::ceil(reach + px * 0.3f));
    c->w = static_cast<int>(std::ceil(width)) + 2 * pad, c->h = static_cast<int>(std::ceil(height)) + 2 * pad;
    if (c->w > 4096 || c->h > 4096 || width <= 0) return -1;
    c->left = std::floor(anchorX) - pad, c->top = -float(pad);
    c->inkTop = float(pad), c->inkBottom = pad + height;
    c->a.assign(static_cast<size_t>(c->w) * c->h, 0);
    const float step = 1.f / k / (2.f * spread);  // the field's change over one output pixel, as sdfCoverage's
    auto fieldAt = [&](int x, int y) { return float((*field)[static_cast<size_t>(y) * tw + x] >> 24) / 255.f; };
    for (const Glyph& g : glyphs) {
        const float lineX = st.align == 1 ? (width - lineW[g.line]) / 2 : st.align == 2 ? width - lineW[g.line] : 0;
        const float baseline = pad + g.line * lineH + ascent * px * (st.lineSpacing > 0 ? st.lineSpacing : 1);
        const float gx = pad + lineX + g.x - g.p.originX * k, gy = baseline - g.p.originY * k;
        const int x0 = std::max(0, static_cast<int>(std::floor(gx))), y0 = std::max(0, static_cast<int>(std::floor(gy)));
        const int x1 = std::min(c->w, static_cast<int>(std::ceil(gx + g.p.w * k))), y1 = std::min(c->h, static_cast<int>(std::ceil(gy + g.p.h * k)));
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                const float fx = std::clamp(g.p.x + (x + 0.5f - gx) / k - 0.5f, float(g.p.x), float(g.p.x + g.p.w - 1));
                const float fy = std::clamp(g.p.y + (y + 0.5f - gy) / k - 0.5f, float(g.p.y), float(g.p.y + g.p.h - 1));
                const int ix = std::clamp(static_cast<int>(fx), 0, tw - 1), iy = std::clamp(static_cast<int>(fy), 0, th - 1);
                const int ix1 = std::min(ix + 1, tw - 1), iy1 = std::min(iy + 1, th - 1);
                const float tx = fx - ix, ty = fy - iy;
                const float f = (fieldAt(ix, iy) * (1 - tx) + fieldAt(ix1, iy) * tx) * (1 - ty) + (fieldAt(ix, iy1) * (1 - tx) + fieldAt(ix1, iy1) * tx) * ty;
                float v = std::clamp((f - 0.5f) / step + 0.5f, 0.f, 1.f);
                v = v * v * (3 - 2 * v);
                uint8_t& a = c->a[static_cast<size_t>(y) * c->w + x];
                a = std::max(a, static_cast<uint8_t>(std::lround(v * 255)));
            }
    }
    return 1;
}

// The outline's shape: the coverage grown by R pixels, antialiased at its edge.
std::vector<uint8_t> styleDilate(const std::vector<uint8_t>& a, int w, int h, float r) {
    if (r <= 0) return a;
    struct Off { int dx, dy; float k; };
    std::vector<Off> offs;
    const int ri = static_cast<int>(std::ceil(r + 1));
    for (int dy = -ri; dy <= ri; dy++)
        for (int dx = -ri; dx <= ri; dx++) {
            // a pixel R away is covered whole, one R + 1 away not at all
            const float k = std::clamp(r + 1 - std::sqrt(float(dx * dx + dy * dy)), 0.f, 1.f);
            if (k > 0) offs.push_back({dx, dy, k});
        }
    std::vector<uint8_t> out(a.size(), 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float best = 0;
            for (const Off& o : offs) {
                const int sx = x + o.dx, sy = y + o.dy;
                if (sx < 0 || sy < 0 || sx >= w || sy >= h) continue;
                best = std::max(best, a[static_cast<size_t>(sy) * w + sx] * o.k);
                if (best >= 255) break;
            }
            out[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::lround(best));
        }
    return out;
}

// A soft copy: three box blurs of radius about R / 2 each way.
std::vector<uint8_t> styleBlur(std::vector<uint8_t> a, int w, int h, float r) {
    const int rb = static_cast<int>(std::lround(r / 2));
    if (rb <= 0) return a;
    std::vector<uint8_t> tmp(a.size());
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sum = 0;
                for (int i = -rb; i <= rb; i++) sum += a[static_cast<size_t>(y) * w + std::clamp(x + i, 0, w - 1)];
                tmp[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(sum / (2 * rb + 1));
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sum = 0;
                for (int i = -rb; i <= rb; i++) sum += tmp[static_cast<size_t>(std::clamp(y + i, 0, h - 1)) * w + x];
                a[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(sum / (2 * rb + 1));
            }
    }
    return a;
}

// The finished picture, premultiplied BGRA: the shadow, then the outline, then the fill, each over the last.
std::vector<uint32_t> styleCompose(const std::vector<uint8_t>& cover, int w, int h, float inkTop, float inkBottom,
                                   const VhTextStyle& st, int H) {
    const float r = std::clamp(st.outline * H, 0.f, kOutlineMaxPx);
    const bool outline = r > 0 && (st.outlineRgba & 255);
    const std::vector<uint8_t> grown = outline ? styleDilate(cover, w, h, r) : std::vector<uint8_t>();
    std::vector<uint8_t> shadow;
    int sdx = 0, sdy = 0;
    if (st.shadowRgba & 255) {
        shadow = styleBlur(outline ? grown : cover, w, h, std::clamp(st.shadowBlur * H, 0.f, kBlurMaxPx));
        sdx = static_cast<int>(std::lround(std::clamp(st.shadowX * H, -256.f, 256.f)));
        sdy = static_cast<int>(std::lround(std::clamp(st.shadowY * H, -256.f, 256.f)));
    }
    auto rgbaF = [](uint32_t c, float out[4]) {
        out[0] = float(c >> 24), out[1] = float((c >> 16) & 255), out[2] = float((c >> 8) & 255), out[3] = float(c & 255) / 255.f;
    };
    float fillTop[4], fillBottom[4], line[4], shade[4];
    rgbaF(st.rgba, fillTop), rgbaF(st.rgbaBottom ? st.rgbaBottom : st.rgba, fillBottom), rgbaF(st.outlineRgba, line), rgbaF(st.shadowRgba, shade);
    std::vector<uint32_t> out(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; y++) {
        const float t = inkBottom > inkTop ? std::clamp((y + 0.5f - inkTop) / (inkBottom - inkTop), 0.f, 1.f) : 0.f;
        float fill[4];
        for (int i = 0; i < 4; i++) fill[i] = fillTop[i] + (fillBottom[i] - fillTop[i]) * t;
        for (int x = 0; x < w; x++) {
            float R = 0, G = 0, B = 0, A = 0;  // premultiplied, 0..255 and 0..1
            auto over = [&](const float c[4], float cov) {
                const float a = c[3] * cov / 255.f;
                if (a <= 0) return;
                R = c[0] * a + R * (1 - a), G = c[1] * a + G * (1 - a), B = c[2] * a + B * (1 - a), A = a + A * (1 - a);
            };
            const size_t i = static_cast<size_t>(y) * w + x;
            if (!shadow.empty()) {
                const int sx = x - sdx, sy = y - sdy;
                if (sx >= 0 && sy >= 0 && sx < w && sy < h) over(shade, shadow[static_cast<size_t>(sy) * w + sx]);
            }
            if (outline) over(line, grown[i]);
            over(fill, cover[i]);
            if (A <= 0) continue;
            auto ch = [](float v) { return static_cast<uint32_t>(std::clamp(std::lround(v), 0L, 255L)); };
            out[i] = ch(A * 255) << 24 | ch(R) << 16 | ch(G) << 8 | ch(B);
        }
    }
    return out;
}

struct StyledMade { int texture; size_t bytes; uint64_t used; int w, h; float left, top; };
std::mutex g_styledLock;
std::map<std::string, StyledMade> g_styledMade;
std::vector<int> g_styledFree;
size_t g_styledBytes = 0;
uint64_t g_styledTick = 0;
constexpr size_t kStyledMaxBytes = size_t(32) << 20, kStyledMaxParts = 512;

// GAMEFONT empty: DirectWrite (or GDI) text in the style's font; else the game's font by that name.
void drawStyled(const std::string& gameFont, const char* utf8, float x, float y, float w, float h, int style) {
    VhTextStyle st;
    if (!utf8 || !*utf8 || !styleOf(style, &st) || !allFinite({x, y, w, h})) return;
    float W = 0, H = 0;
    if (!overlayClientSize(&W, &H)) return;
    const float boxW = w > 0 ? w * W : 0, boxH = h > 0 ? h * H : 0;
    const bool soft = g_softText.load();
    std::string key = gameFont + '\x1f' + utf8 + '\x1f';
    key.append(reinterpret_cast<const char*>(&st), sizeof st);
    const int dims[4] = {static_cast<int>(std::lround(boxW)), static_cast<int>(std::lround(boxH)), static_cast<int>(H), soft};
    key.append(reinterpret_cast<const char*>(dims), sizeof dims);
    StyledMade made{-1};
    {
        std::lock_guard<std::mutex> lock(g_styledLock);
        if (auto it = g_styledMade.find(key); it != g_styledMade.end()) it->second.used = ++g_styledTick, made = it->second;
    }
    if (made.texture < 0) {
        Cover c;
        const std::wstring s = wide(utf8);
        const bool ok = gameFont.empty() ? (soft ? coverGdi(s, st, float(dims[0]), float(dims[1]), dims[2], &c)
                                                 : coverDWrite(s, st, float(dims[0]), float(dims[1]), dims[2], &c))
                                         : coverGame(gameFont, s, st, float(dims[0]), float(dims[1]), dims[2], &c) == 1;
        if (!ok || c.w <= 0 || c.h <= 0) return;
        // the gradient runs over the drawn letters, top to bottom, not the lines' boxes (which start above capitals)
        for (int y = 0, first = -1; y < c.h; y++)
            if (std::any_of(c.a.begin() + static_cast<size_t>(y) * c.w, c.a.begin() + static_cast<size_t>(y + 1) * c.w, [](uint8_t v) { return v > 0; })) {
                if (first < 0) first = y, c.inkTop = float(y);
                c.inkBottom = float(y + 1);
            }
        const std::vector<uint32_t> px = styleCompose(c.a, c.w, c.h, c.inkTop, c.inkBottom, st, dims[2]);
        const size_t bytes = px.size() * 4;
        int reuse = -1;
        {
            std::lock_guard<std::mutex> lock(g_styledLock);
            while (!g_styledMade.empty() && (g_styledBytes + bytes > kStyledMaxBytes || g_styledMade.size() >= kStyledMaxParts)) {
                auto oldest = std::min_element(g_styledMade.begin(), g_styledMade.end(), [](auto& a, auto& b) { return a.second.used < b.second.used; });
                g_styledBytes -= oldest->second.bytes;
                g_styledFree.push_back(oldest->second.texture);
                g_styledMade.erase(oldest);
            }
            if (!g_styledFree.empty()) reuse = g_styledFree.back(), g_styledFree.pop_back();
        }
        const int tex = reuse >= 0 && setTexturePixels(reuse, px.data(), c.w, c.h) ? reuse : createTextureFromPixels(px.data(), c.w, c.h);
        if (tex < 0) return;
        made = {tex, bytes, 0, c.w, c.h, c.left, c.top};
        std::lock_guard<std::mutex> lock(g_styledLock);
        made.used = ++g_styledTick;
        g_styledMade[key] = made;
        g_styledBytes += bytes;
    }
    // whole pixels, so the picture lands 1:1 on the window's
    const float px = std::round(x * W + made.left), py = std::round(y * H + made.top);
    drawImage(made.texture, px / W, py / H, made.w / W, made.h / H, 1.f);
}
}  // namespace

VH_API int textStyleCreate(const VhTextStyle* style) {
    if (!style || style->size < 8) return -1;
    VhTextStyle st{};
    memcpy(&st, style, std::min<size_t>(style->size, sizeof st));
    st.size = sizeof st;
    if (!allFinite({st.textSize, st.outline, st.shadowX, st.shadowY, st.shadowBlur, st.tracking, st.lineSpacing})) return -1;
    std::lock_guard<std::mutex> lock(g_styleLock);
    for (size_t i = 0; i < g_styles.size(); i++)
        if (!memcmp(&g_styles[i], &st, sizeof st)) return static_cast<int>(i);
    if (g_styles.size() >= kStylesMax) return -1;
    g_styles.push_back(st);
    return static_cast<int>(g_styles.size() - 1);
}

VH_API void drawTextStyled(const char* utf8, float x, float y, float w, float h, int style) { drawStyled({}, utf8, x, y, w, h, style); }

VH_API void drawGameText(const char* font, const char* utf8, float x, float y, float w, float h, int style) {
    if (font && *font) drawStyled(font, utf8, x, y, w, h, style);
}
