// Renders a sample draw list through the overlay's own paint code into a PNG,
// without the game: rects, text, an image (both sizes), and notifications.
// Then (0.3.4) checks the changed-area repaints the way the overlay window does them (a DIB, a DC render target bound
// to the changed part alone): for each change to a menu-like list, painting only the changed part over the old
// picture must give the same pixels as painting the new list whole.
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

// A menu as Kerosene draws one: a panel, a banner image, rows of text in three alignments, a highlight, a scroll bar,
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
        drawText("kerosene.gg  v0.11.1", 0.95f, 0.95f, 0.018f, 0xFFFFFF90, 2);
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
    char path[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, image, -1, path, sizeof(path), nullptr, nullptr);
    const int tex = createTexture(path);  // its own id: a texture belongs to the render target that decoded it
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
    return failed ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fprintf(stderr, "usage: overlaytest <image> <out.png>\n"); return 2; }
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

    rt->BeginDraw();
    paintArea(rt, dw, wic, g_building, nullptr, w, h, {0, 0, float(w), float(h)});
    HRESULT hr = rt->EndDraw();

    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    bool ok = SUCCEEDED(hr) && tex == 0 && SUCCEEDED(wic->CreateStream(&stream)) &&
              SUCCEEDED(stream->InitializeFromFilename(argv[2], GENERIC_WRITE)) &&
              SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
              SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
              SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
              SUCCEEDED(frame->WriteSource(target, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    printf("%s: %zu items, texture %d\n", ok ? "PASS" : "FAIL", g_building.size(), tex);
    const int dirtyFailed = dirtyCheck(d2d, dw, wic, argv[1]);
    return ok && !dirtyFailed ? 0 : 1;
}
