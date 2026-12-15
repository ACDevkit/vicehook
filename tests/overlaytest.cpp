// Renders a sample draw list through the overlay's own paint code into a PNG,
// without the game: rects, text, an image (both sizes), and notifications.
// Then checks the part-window repaints the way the overlay window does them (a DIB, a DC render target bound to the
// changed part alone): for each change to a menu-like list, painting only the changed part over the old picture must
// give the same pixels as painting the new list whole. Then that a notification's time starts when it can first be
// seen, and that early ones wait their turn.
//   overlaytest.exe <image file> <out.png>
#include "../src/overlay.cpp"

#include <cstdarg>

void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

std::atomic<bool> g_perfLog{false};  // core.cpp's, which this test doesn't build
double perfMs() { return static_cast<double>(GetTickCount64()); }

const std::wstring& vhDir() {
    static std::wstring d = L".";
    return d;
}

namespace {

// One draw list, built through the plugin calls.
template <class F>
std::vector<Item> listOf(F build) {
    overlayBeginFrame();
    build();
    return g_building;
}

// A menu as a plugin draws one: a panel, a banner image, rows of text in three alignments, a highlight, a scroll bar,
// and two notifications; `sel` is the highlighted row, the rest varies what changes.
std::vector<Item> menuList(int tex, int sel, const char* value, uint32_t toastAlpha, bool thirdToast, float imgX,
                           const char* title) {
    return listOf([&] {
        drawRect(0.05f, 0.08f, 0.25f, 0.62f, 0x0E1118E8);
        drawImage(tex, imgX, 0.08f, 0.25f, 0, 1.f);
        drawText(title, 0.175f, 0.12f, 0.035f, 0xFFFFFFFF, 1);
        for (int i = 0; i < 16; ++i) {
            const float y = 0.22f + i * 0.028f;
            if (i == sel) drawRect(0.05f, y - 0.002f, 0.25f, 0.026f, 0x3E9AFFD0);
            char row[64];
            snprintf(row, sizeof row, "Row %d with some words %s", i + 1, i == 3 ? "and a long tail of text" : "");
            drawText(row, 0.06f, y, 0.019f, i == sel ? 0x0E1118FF : 0xF2F2F7FF, 0);
            drawText(i == 5 ? value : "On", 0.29f, y, 0.019f, i == sel ? 0x0E1118FF : 0xA0A8B8FF, 2);
        }
        drawRect(0.298f, 0.22f + sel * 0.01f, 0.002f, 0.08f, 0x3E9AFFFF);  // scroll bar
        drawRect(0.015f, 0.82f, 0.30f, 0.040f, 0x0E1118E8);
        drawText("Restored 19 options from last time", 0.026f, 0.829f, 0.019f, 0xF2F2F700 | toastAlpha, 0);
        if (thirdToast) {
            drawRect(0.015f, 0.774f, 0.30f, 0.040f, 0x0E1118E8);
            drawText("Plugins reloaded: 1 unloaded, 1 loaded", 0.026f, 0.783f, 0.019f, 0xF2F2F7FF, 0);
        }
        drawText("example.org  v1.2.3", 0.95f, 0.95f, 0.018f, 0xFFFFFF90, 2);
    });
}

// Paints `items` (part `area` of the w x h picture) through a DC render target bound to that part, as the overlay does.
bool paintDc(ID2D1DCRenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, HDC mem, const std::vector<Item>& items,
             const std::vector<dirty::Box>& boxes, int w, int h, const dirty::Box& area) {
    RECT r{LONG(area.l), LONG(area.t), LONG(area.r), LONG(area.b)};
    if (FAILED(rt->BindDC(mem, &r))) return false;
    rt->BeginDraw();
    paintArea(rt, dw, wic, items, &boxes, w, h, area);
    return SUCCEEDED(rt->EndDraw());
}

int dirtyCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic, const wchar_t* image) {
    const int w = 1280, h = 720;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                              D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                              96.f, 96.f);
    ID2D1DCRenderTarget* rt = nullptr;
    if (FAILED(d2d->CreateDCRenderTarget(&props, &rt))) { printf("FAIL: no DC render target\n"); return 1; }
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    HDC mem = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) { printf("FAIL: no DIB\n"); return 1; }
    SelectObject(mem, dib);
    const uint32_t* px = static_cast<const uint32_t*>(bits);
    const size_t n = size_t(w) * h;
    // A copy of the image under its own path, so its own id: a texture belongs to the render target that decoded it,
    // and the image's own path was decoded by the WIC target above.
    wchar_t copy[MAX_PATH];
    GetTempPathW(MAX_PATH, copy);
    wcscat_s(copy, L"vh-overlaytest-dirty.png");
    CopyFileW(image, copy, FALSE);
    char path[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, copy, -1, path, sizeof(path), nullptr, nullptr);
    const int tex = createTexture(path);
    const dirty::Box whole{0, 0, float(w), float(h)};
    auto boxesOf = [&](const std::vector<Item>& items) {
        std::vector<dirty::Box> b;
        for (auto& it : items) b.push_back(itemBox(rt, dw, wic, it, w, h));
        return b;
    };
    struct Case {
        const char* what;
        std::vector<Item> before, after;
    };
    const auto base = menuList(tex, 4, "x2", 0xFF, false, 0.05f, "Vehicle Options");
    const Case cases[] = {
        {"the highlight moves down a row", base, menuList(tex, 5, "x2", 0xFF, false, 0.05f, "Vehicle Options")},
        {"a value changes", base, menuList(tex, 4, "x16", 0xFF, false, 0.05f, "Vehicle Options")},
        {"a notification fades", base, menuList(tex, 4, "x2", 0x80, false, 0.05f, "Vehicle Options")},
        {"a notification comes", base, menuList(tex, 4, "x2", 0xFF, true, 0.05f, "Vehicle Options")},
        {"a notification goes", menuList(tex, 4, "x2", 0xFF, true, 0.05f, "Vehicle Options"), base},
        {"the image moves", base, menuList(tex, 4, "x2", 0xFF, false, 0.06f, "Vehicle Options")},
        {"the title changes", base, menuList(tex, 4, "x2", 0xFF, false, 0.05f, "Wardrobe")},
        {"several at once", base, menuList(tex, 9, "None", 0x30, true, 0.05f, "Traffic & Peds")},
        {"everything goes", base, listOf([] {})},
        {"everything comes", listOf([] {}), base},
        // Text the menu-like list doesn't have: big, other scripts (font fallback), two lines, past the window's edges,
        // and an alignment outside 0-2 (drawn left-aligned, as it always was).
        {"big text changes", listOf([] { drawText("Gg Jy Big title", 0.5f, 0.3f, 0.12f, 0xFFFFFFFF, 1); }),
         listOf([] { drawText("Qq Pj Other title", 0.5f, 0.3f, 0.12f, 0xFFFFFFFF, 1); })},
        {"other scripts", listOf([] { drawText(u8"\u8bbe\u7f6e \u0420\u0443\u0441 \u00c7\u015f", 0.4f, 0.5f, 0.03f, 0xFFFFFFFF, 0); }),
         listOf([] { drawText(u8"\u9009\u9879 \u0422\u0435\u0441\u0442 \u011e\u0131", 0.4f, 0.5f, 0.03f, 0xFFFFFFFF, 0); })},
        {"two lines", listOf([] { drawText("first line\nsecond line", 0.2f, 0.6f, 0.03f, 0xFFFFFFFF, 0); }),
         listOf([] { drawText("first line\nanother line", 0.2f, 0.6f, 0.03f, 0xFFFFFFFF, 0); })},
        {"past the edges", listOf([] {
             drawText("off the right edge of the window", 0.9f, 0.4f, 0.04f, 0xFFFFFFFF, 0);
             drawText("off the left", 0.02f, 0.45f, 0.04f, 0xFFFFFFFF, 2);
             drawRect(-0.1f, 0.9f, 0.3f, 0.2f, 0x3E9AFFFF);
         }),
         listOf([] {
             drawText("off the right edge, changed", 0.9f, 0.4f, 0.04f, 0xFFFFFFFF, 0);
             drawText("off the left, changed", 0.02f, 0.45f, 0.04f, 0xFFFFFFFF, 2);
             drawRect(-0.1f, 0.92f, 0.3f, 0.2f, 0x3E9AFFFF);
         })},
        {"alignment 3 and a negative rectangle", listOf([] {
             drawText("align 3", 0.3f, 0.2f, 0.04f, 0xFFFFFFFF, 3);
             drawRect(0.6f, 0.6f, -0.1f, -0.1f, 0xFF8000FF);
         }),
         listOf([] {
             drawText("align 3 changed", 0.3f, 0.2f, 0.04f, 0xFFFFFFFF, 3);
             drawRect(0.62f, 0.6f, -0.1f, -0.1f, 0xFF8000FF);
         })},
    };
    int failed = 0;
    for (const Case& c : cases) {
        const auto boxesBefore = boxesOf(c.before);
        // The new list painted whole: what the picture must be.
        std::vector<uint32_t> want;
        if (!paintDc(rt, dw, wic, mem, c.after, boxesOf(c.after), w, h, whole)) { printf("FAIL %s: paint\n", c.what); return 1; }
        GdiFlush();
        want.assign(px, px + n);
        // The old list painted whole, then the changed part of the new one over it.
        if (!paintDc(rt, dw, wic, mem, c.before, boxesBefore, w, h, whole)) { printf("FAIL %s: paint\n", c.what); return 1; }
        std::vector<dirty::Box> boxesAfter;
        const dirty::Box area = dirty::snap(dirty::changed(c.before, boxesBefore, c.after, boxesAfter,
                                                           [&](const Item& it) { return itemBox(rt, dw, wic, it, w, h); }),
                                            w, h);
        if (!area.empty() && !paintDc(rt, dw, wic, mem, c.after, boxesAfter, w, h, area)) { printf("FAIL %s: paint\n", c.what); return 1; }
        GdiFlush();
        size_t diff = 0, first = n;
        for (size_t i = 0; i < n; ++i)
            if (px[i] != want[i] && diff++ == 0) first = i;
        printf("%s %s: repainted %.0fx%.0f at %.0f,%.0f (%.1f%% of the window)", diff ? "FAIL" : "PASS", c.what,
               area.r - area.l, area.b - area.t, area.l, area.t, 100.0 * area.area() / whole.area());
        if (diff) printf(", %zu pixels differ, first at %zu,%zu", diff, first % w, first / w);
        printf("\n");
        failed += diff != 0;
    }
    rt->Release();
    DeleteObject(dib);
    DeleteDC(mem);
    DeleteFileW(copy);
    return failed ? 1 : 0;
}

}  // namespace

bool g_front = true;  // stands in for the game window being in front (this test has no game window)

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fprintf(stderr, "usage: overlaytest <image> <out.png>\n"); return 2; }
    g_toastsSeen = [] { return g_front; };
    const int w = 1280, h = 720;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ID2D1Factory* d2d = nullptr;
    IDWriteFactory* dw = nullptr;
    IWICImagingFactory* wic = nullptr;
    IWICBitmap* target = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d)) ||
        FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dw))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(
            target, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            &rt))) {
        fprintf(stderr, "no Direct2D/WIC\n");
        return 2;
    }

    char path[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, argv[1], -1, path, sizeof(path), nullptr, nullptr);
    overlayBeginFrame();
    drawRect(0, 0, 1, 1, 0x30405080);  // stands in for the game
    int tex = createTexture(path);
    drawImage(tex, 0.55f, 0.05f, 0.40f, 0, 1.f);         // aspect kept
    drawImage(tex, 0.55f, 0.55f, 0.20f, 0.15f, 0.5f);    // stretched, half opacity
    drawImage(createTexture("no-such-file.png"), 0, 0, 1, 1, 1.f);  // -1: draws nothing
    drawText("drawText left", 0.03f, 0.05f, 0.04f, 0xFFFFFFFF, 0);
    drawText("centre", 0.25f, 0.12f, 0.04f, 0x2EE6D6FF, 1);
    showNotification("First notification");
    showNotification("Plugins reloaded: 1 unloaded, 1 loaded");
    showNotification("Native count done: see ViceTrace.log");
    overlayToasts();

    // getTextWidth's measure against what paint draws: a text alone, its rightmost painted pixel.
    const float size = 0.04f, at = 0.03f;
    const std::wstring sample = L"drawText left";
    float wide1 = textWidthPx(sample, size, h, false), wide2 = textWidthPx(sample + sample, size, h, false);
    int right = -1;
    rt->BeginDraw();
    paint(rt, dw, wic, {{TEXT_, at, 0.05f, 0, size, 0xFFFFFFFF, 0, sample}}, w, h);
    WICRect all{0, 0, w, h};
    IWICBitmapLock* bits = nullptr;
    UINT len = 0;
    BYTE* px = nullptr;
    if (SUCCEEDED(rt->EndDraw()) && SUCCEEDED(target->Lock(&all, WICBitmapLockRead, &bits)) &&
        SUCCEEDED(bits->GetDataPointer(&len, &px)))
        for (int y = 0; y < h; y++)
            for (int x = w - 1; x > right; x--)
                if (px[(y * w + x) * 4 + 3]) right = x;
    if (bits) bits->Release();
    float slack = 0.2f * textPx(size, h);  // side bearings and antialiasing
    bool drawn = right >= 0 && std::abs(at * w + wide1 - right) <= slack;
    printf("%s text width (DirectWrite): measured %.1f px, drawn to x %d (from %.1f), twice the text %.1f px\n",
           drawn && std::abs(wide2 - 2 * wide1) <= slack ? "pass" : "FAIL", wide1, right, at * w, wide2);
    float gdi1 = textWidthPx(L"W", size, h, true), gdi2 = textWidthPx(L"WW", size, h, true);
    bool soft = gdi1 > 0 && std::abs(gdi2 - 2 * gdi1) <= 2 && textWidthPx(L"", size, h, true) == 0 &&
                textWidthPx(L"", size, h, false) == 0 && getTextWidth("W", size) == 0;
    printf("%s text width (GDI): W %.0f px, WW %.0f px; nothing for an empty text or without a game window\n",
           soft ? "pass" : "FAIL", gdi1, gdi2);
    const bool widthOk = drawn && soft && std::abs(wide2 - 2 * wide1) <= slack;

    rt->BeginDraw();
    paint(rt, dw, wic, g_building, w, h);
    HRESULT hr = rt->EndDraw();

    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = SUCCEEDED(hr) && widthOk && tex == 0 && SUCCEEDED(wic->CreateStream(&stream)) &&
              SUCCEEDED(stream->InitializeFromFilename(argv[2], GENERIC_WRITE)) &&
              SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
              SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
              SUCCEEDED(frame->WriteSource(target, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    const size_t items = g_building.size();

    // Textures: a path registered again (a plugin reloaded) keeps its id, and past kDecodedMax decoded images the one
    // drawn longest ago is let go (decoded again when next drawn). 70 copies of the image, each drawn in a frame.
    const bool sameId = createTexture(path) == tex;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::vector<std::wstring> copies;
    std::vector<int> ids;
    for (int i = 0; i < 70; i++) {
        copies.push_back(std::wstring(tmp) + L"vh-overlaytest-" + std::to_wstring(i) + L".png");
        CopyFileW(argv[1], copies.back().c_str(), FALSE);
        char u[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, copies.back().c_str(), -1, u, sizeof(u), nullptr, nullptr);
        ids.push_back(createTexture(u));
        rt->BeginDraw();
        paint(rt, dw, wic, {{IMAGE_, 0, 0, 0.1f, 0.1f, 255, ids.back(), {}}}, w, h);
        rt->EndDraw();
    }
    size_t decoded = 0;
    for (auto& t : g_textures) decoded += t.bitmap != nullptr;
    const bool capped = ids.front() >= 0 && decoded == kDecodedMax && !g_textures[ids.front()].bitmap &&
                        g_textures[ids.back()].bitmap;
    for (auto& c : copies) DeleteFileW(c.c_str());
    printf("%s a texture path registered again keeps its id; %zu of 71 drawn images stay decoded (at most %zu)\n",
           sameId && capped ? "pass" : "FAIL", decoded, kDecodedMax);
    ok = ok && sameId && capped;

    // Part-window repaints give the same pixels as whole ones.
    const bool partsOk = dirtyCheck(d2d, dw, wic, argv[1]) == 0;
    ok = ok && partsOk;

    // Plugins load, and may toast, about 45 s before the game's first frame: a toast sent long before it is first
    // drawn still shows, while the sample's, drawn above, have run out by then.
    showNotification("Sent before the first frame");
    Sleep(static_cast<DWORD>(kToastMs) + 100);
    overlayBeginFrame();
    overlayToasts();
    const bool late = g_building.size() == 3;  // one toast: its box, its bar and its text
    printf("%s a toast sent %llu ms before it is first drawn still shows\n", late ? "pass" : "FAIL", kToastMs + 100);
    ok = ok && late;

    // Seven toasts sent before the first frame: none is dropped unseen. The 5 oldest show, then the other 2 once those
    // have run out (their times are set to have run out, not waited for).
    for (auto& t : g_toasts) t.until = 1;  // the toast above
    for (int i = 1; i <= 7; i++) showNotification(("Early toast " + std::to_string(i)).c_str());
    overlayBeginFrame();
    overlayToasts();
    const bool round1 = g_building.size() == 15 && g_building[2].str == L"Early toast 5" &&
                        g_building[14].str == L"Early toast 1";  // the 5 oldest, newest at the bottom
    for (auto& t : g_toasts)
        if (t.until) t.until = 1;
    overlayBeginFrame();
    overlayToasts();
    const bool queued = round1 && g_building.size() == 6 && g_building[2].str == L"Early toast 7" &&
                        g_building[5].str == L"Early toast 6";
    printf("%s seven toasts sent before the first frame all show, 5 and then 2\n", queued ? "pass" : "FAIL");
    ok = ok && queued;

    // While the player is in another window the overlay is hidden: a toast drawn then keeps its time until the game is
    // in front again, and only then starts it.
    for (auto& t : g_toasts) t.until = 1;  // the toasts above
    g_front = false;
    showNotification("Sent while the game is behind another window");
    overlayBeginFrame();
    overlayToasts();
    overlayBeginFrame();
    overlayToasts();  // a frame later, still behind: drawn (for an overlay snapshot), its time not started
    const bool waits = g_toasts.size() == 1 && g_toasts[0].until == 0 && g_building.size() == 3;
    g_front = true;
    overlayBeginFrame();
    overlayToasts();
    const bool starts = g_toasts.size() == 1 && g_toasts[0].until > GetTickCount64() && g_building.size() == 3 &&
                        g_building[2].str == L"Sent while the game is behind another window";
    printf("%s a toast's time starts only once the game is in front\n", waits && starts ? "pass" : "FAIL");
    ok = ok && waits && starts;

    // The real test behind g_toastsSeen: seen only while the window the overlay thread found and published is in front
    // or in plain view. A window of ours, shown without being activated, is found; minimized, it is not seen. Last: the
    // thread keeps running.
    HWND fg = GetForegroundWindow();
    g_owner = fg;
    const bool front = !fg || IsIconic(fg) || toastsSeen() || GetForegroundWindow() != fg;  // none in front: CI
    g_owner = nullptr;
    const bool none = !toastsSeen();
    HWND game = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 64, 64, nullptr,
                                nullptr, nullptr, nullptr);
    ShowWindow(game, SW_SHOWNOACTIVATE);
    overlayStart();
    for (ULONGLONG end = GetTickCount64() + 10000; g_owner.load() != game && GetTickCount64() < end;) Sleep(10);
    const bool published = game && g_owner.load() == game;
    ShowWindow(game, SW_SHOWMINNOACTIVE);
    const bool behind = !toastsSeen();  // found, but minimized: not seen
    printf("%s toasts are seen only while the window the overlay thread found is in front or in plain view\n",
           front && none && published && behind ? "pass" : "FAIL");
    ok = ok && front && none && published && behind;
    printf("%s: %zu items, texture %d\n", ok ? "PASS" : "FAIL", items, tex);
    return ok ? 0 : 1;
}
