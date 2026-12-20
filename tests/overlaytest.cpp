// Renders a sample draw list through the overlay's own paint code into a PNG,
// without the game: rects, text, an image (both sizes), and notifications.
// Then checks the part-window repaints the way the overlay window does them (a DIB, a DC render target bound to the
// changed part alone): for each change to a menu-like list, painting only the changed part over the old picture must
// give the same pixels as painting the new list whole. Then that a notification's time starts when it can first be
// seen, and that early ones wait their turn.
//   overlaytest.exe <image file> <out.png>
#include "../src/overlay.cpp"
#include "../menu/settings.h"
#include "../menu/theme.h"

#include <functional>
#include <thread>

#include <cstdarg>

#include "../menu/luahost.h"

void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

std::atomic<bool> g_perfLog{false};  // core.cpp's, which this test doesn't build
double perfMs() { return static_cast<double>(GetTickCount64()); }
bool frameInFrameNow() { return false; }  // present.cpp's, which this test doesn't build: the overlay keeps its window
void framePicture(const uint32_t*, int, int, RECT, int, int) {}
void phonePictureSet(const uint32_t*, int, int) {}  // present.cpp's (B14)

const std::wstring& vhDir() {
    static std::wstring d = L".";
    return d;
}

// gameatlas.cpp's, which this test doesn't build: a stand-in "box" font for drawGameText, every character the same
// square glyph in a 32 x 32 distance field (4 px reach), 20 px advance at 32 px to the em
int g_boxAtlas = -1;
VH_API int gameAtlas(int*, int*, int*, float*) { return -1; }
VH_API BOOL gameAtlasFont(int, char*, int, float*, float*) { return FALSE; }
VH_API int gameAtlasSdf(const char* font, int* texture, int* width, int* height, float* em, float* spread) {
    if (!font || strcmp(font, "box")) return -1;
    if (g_boxAtlas < 0) {
        std::vector<uint32_t> px(32 * 32);
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 32; x++) {
                const float inside = std::min({x + 0.5f - 8, 24 - (x + 0.5f), y + 0.5f - 8, 24 - (y + 0.5f)});
                const uint32_t v = static_cast<uint32_t>(std::clamp(0.5f + inside / 8, 0.f, 1.f) * 255 + 0.5f);
                px[y * 32 + x] = v << 24 | v << 16 | v << 8 | v;
            }
        g_boxAtlas = createTextureFromPixels(px.data(), 32, 32);
    }
    *texture = g_boxAtlas, *width = 32, *height = 32, *em = 32, *spread = 4;
    return 1;
}
VH_API BOOL gameAtlasSdfGlyph(const char*, const char* font, uint32_t, VhAtlasPlace* out) {
    if (!font || strcmp(font, "box")) return FALSE;
    *out = {0, 0, 32, 32, 8, 24, 20};
    return TRUE;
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

// Paints `items` (part `area` of the w x h picture) through a DC render target bound to that part, as the overlay does;
// `bits` is the DIB selected into mem (for drawImageAdd).
bool paintDc(ID2D1DCRenderTarget* rt, IDWriteFactory* dw, IWICImagingFactory* wic, HDC mem, uint32_t* bits,
             const std::vector<Item>& items, const std::vector<dirty::Box>& boxes, int w, int h, const dirty::Box& area) {
    RECT r{LONG(area.l), LONG(area.t), LONG(area.r), LONG(area.b)};
    if (FAILED(rt->BindDC(mem, &r))) return false;
    rt->BeginDraw();
    const HRESULT midway = paintArea(rt, dw, wic, items, &boxes, w, h, area, bits, w);
    return SUCCEEDED(rt->EndDraw()) && SUCCEEDED(midway);
}

// A w x h DIB with a DC render target, as the overlay window's picture.
struct DcPicture {
    int w = 0, h = 0;
    ID2D1DCRenderTarget* rt = nullptr;
    HDC mem = nullptr;
    HBITMAP dib = nullptr;
    uint32_t* px = nullptr;
    bool make(ID2D1Factory* d2d, int width, int height) {
        w = width;
        h = height;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                                                  96.f, 96.f);
        if (FAILED(d2d->CreateDCRenderTarget(&props, &rt))) return false;
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        mem = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        dib = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib) return false;
        SelectObject(mem, dib);
        px = static_cast<uint32_t*>(bits);
        return true;
    }
    ~DcPicture() {
        if (rt) rt->Release();
        if (dib) DeleteObject(dib);
        if (mem) DeleteDC(mem);
    }
};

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
        float most = 1;  // the share of the window the repaint may take at most (a change that should stay small)
        // How far a channel may be off. Direct2D samples a mask's grid with a rounding that depends on where the target
        // starts: a part repainted under a mask can be 1 off (of 255) from a whole repaint. A grid placed wrong is
        // tens off, and the error doesn't add up (a part repainted is painted from scratch).
        int slack = 0;
    };
    // The 0.11.0 calls: a mask whose grid is uneven across the window (a misplaced grid shows in a partial repaint), an
    // additive image over a backdrop, a polygon, a line.
    static const uint8_t gridA[12] = {0, 90, 255, 40, 200, 255, 120, 10, 255, 60, 180, 30};
    static const uint8_t gridB[12] = {0, 90, 255, 40, 200, 255, 120, 10, 255, 60, 180, 31};
    auto masked = [](const uint8_t* grid, float rowY) {
        return listOf([&] {
            beginMask(grid, 4, 3);
            drawRect(0, 0, 1, 1, 0xE0E0E0FF);
            drawRect(0.40f, rowY, 0.05f, 0.03f, 0xFF4000FF);
            endMask();
            drawRect(0.9f, 0.9f, 0.05f, 0.05f, 0x00FF00FF);
        });
    };
    // A rectangle drawn over the glow after it: the drawing that goes on after a drawImageAdd keeps its place in a
    // partial repaint (its translation).
    auto added = [tex](float x, uint32_t under) {
        return listOf([&] {
            drawRect(0, 0, 1, 1, 0x202830FF);
            drawRect(0.45f, 0.45f, 0.05f, 0.05f, under);
            drawImageAdd(tex, x, 0.3f, 0.4f, 0.4f, 0x8080FF60);
            drawRect(0.47f, 0.47f, 0.05f, 0.02f, 0xFFFFFF80);
        });
    };
    // Three glows over the same pixels (drawn in one go), or with a rectangle between the first two.
    auto glows = [tex](uint32_t under, bool between) {
        return listOf([&] {
            drawRect(0, 0, 1, 1, 0x202830FF);
            drawRect(0.45f, 0.45f, 0.05f, 0.05f, under);
            drawImageAdd(tex, 0.3f, 0.3f, 0.4f, 0.4f, 0x40404060);
            if (between) drawRect(0.46f, 0.40f, 0.02f, 0.2f, 0x00FF0080);
            drawImageAdd(tex, 0.3f, 0.3f, 0.4f, 0.4f, 0x40404060);
            drawImageAdd(tex, 0.3f, 0.3f, 0.4f, 0.4f, 0x40404060);
            drawRect(0.47f, 0.47f, 0.05f, 0.02f, 0xFFFFFF80);
        });
    };
    auto triangle = [](float dx) {
        return listOf([&] {
            const float p[] = {0.10f + dx, 0.10f, 0.20f + dx, 0.12f, 0.14f + dx, 0.25f};
            drawPoly(p, 3, 0x40C060FF);
        });
    };
    auto line = [](float dx) { return listOf([&] { drawLine(0.5f + dx, 0.5f, 0.7f + dx, 0.8f, 0.004f, 0xFFFFFFFF); }); };
    auto fontRow = [](int font) { return listOf([&] { drawTextFont("Font row 12", 0.3f, 0.3f, 0.03f, 0xFFFFFFFF, 0, font); }); };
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
        {"a polygon moves (only its box)", triangle(0), triangle(0.01f), 0.05f},
        {"a diagonal line moves 1 px (only its box)", line(0), line(1.f / w), 0.12f},
        {"a row's font changes", fontRow(1), fontRow(4), 0.1f},
        {"the mask grid changes (the whole window)", masked(gridA, 0.3f), masked(gridB, 0.3f)},
        {"an item inside an unchanged mask changes (the grid lines up)", masked(gridA, 0.3f), masked(gridA, 0.34f), 0.05f, 1},
        {"an additive image moves", added(0.30f, 0x3E9AFFFF), added(0.31f, 0x3E9AFFFF)},
        {"something under an unchanged additive image changes (redrawn, clipped)", added(0.30f, 0x3E9AFFFF),
         added(0.30f, 0xFF4000FF), 0.05f},
        {"something under three glows changes", glows(0x3E9AFFFF, false), glows(0xFF4000FF, false), 0.05f},
        {"something under two glows with a rectangle between changes", glows(0x3E9AFFFF, true),
         glows(0xFF4000FF, true), 0.05f},
        {"three glows come", listOf([] {}), glows(0x3E9AFFFF, false)},
    };
    int failed = 0;
    for (const Case& c : cases) {
        const auto boxesBefore = boxesOf(c.before);
        // The new list painted whole: what the picture must be.
        std::vector<uint32_t> want;
        if (!paintDc(rt, dw, wic, mem, static_cast<uint32_t*>(bits), c.after, boxesOf(c.after), w, h, whole)) { printf("FAIL %s: paint\n", c.what); return 1; }
        GdiFlush();
        want.assign(px, px + n);
        // The old list painted whole, then the changed part of the new one over it.
        if (!paintDc(rt, dw, wic, mem, static_cast<uint32_t*>(bits), c.before, boxesBefore, w, h, whole)) { printf("FAIL %s: paint\n", c.what); return 1; }
        std::vector<dirty::Box> boxesAfter;
        const dirty::Box area = dirty::snap(dirty::changed(c.before, boxesBefore, c.after, boxesAfter,
                                                           [&](const Item& it) { return itemBox(rt, dw, wic, it, w, h); }),
                                            w, h);
        if (!area.empty() && !paintDc(rt, dw, wic, mem, static_cast<uint32_t*>(bits), c.after, boxesAfter, w, h, area)) { printf("FAIL %s: paint\n", c.what); return 1; }
        GdiFlush();
        size_t diff = 0, first = n;
        int worst = 0;
        for (size_t i = 0; i < n; ++i) {
            if (px[i] == want[i]) continue;
            int off = 0;
            for (int s = 0; s < 32; s += 8) off = std::max(off, std::abs(int((px[i] >> s) & 0xFF) - int((want[i] >> s) & 0xFF)));
            worst = std::max(worst, off);
            if (off > c.slack && diff++ == 0) first = i;
        }
        const bool kept = area.area() <= c.most * whole.area();
        printf("%s %s: repainted %.0fx%.0f at %.0f,%.0f (%.1f%% of the window)", diff || !kept ? "FAIL" : "PASS", c.what,
               area.r - area.l, area.b - area.t, area.l, area.t, 100.0 * area.area() / whole.area());
        if (diff) printf(", %zu pixels differ, first at %zu,%zu, by up to %d", diff, first % w, first / w, worst);
        else if (worst) printf(", channels at most %d off", worst);
        if (!kept) printf(", more than %.0f%%", 100.0 * c.most);
        printf("\n");
        failed += diff != 0 || !kept;
    }
    rt->Release();
    DeleteObject(dib);
    DeleteDC(mem);
    DeleteFileW(copy);
    return failed ? 1 : 0;
}


// A w x h 24-bit BMP of one colour (0xRRGGBB), for images whose pixels are known.
bool writeBmp(const wchar_t* path, int w, int h, uint32_t rgb) {
    const int row = (w * 3 + 3) & ~3;
    BITMAPFILEHEADER fh{0x4D42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + row * h), 0, 0,
                        DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER))};
    BITMAPINFOHEADER ih{sizeof(BITMAPINFOHEADER), w, h, 1, 24, BI_RGB, DWORD(row * h), 0, 0, 0, 0};
    std::vector<BYTE> px(size_t(row) * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            BYTE* p = &px[size_t(y) * row + x * 3];
            p[0] = BYTE(rgb), p[1] = BYTE(rgb >> 8), p[2] = BYTE(rgb >> 16);
        }
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&ih, sizeof ih, 1, f);
    fwrite(px.data(), 1, px.size(), f);
    fclose(f);
    return true;
}

std::string utf8Of(const std::wstring& w) {
    char b[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr);
    return b;
}

std::wstring tempFile(const wchar_t* name) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    return std::wstring(tmp) + name;
}

// The 0.11.0 drawing calls on a 64 x 32 picture, through both paint paths: Direct2D on a
// DC target and DIB (as the overlay window), and the software path (Wine). Text is compared on Direct2D only: the
// software path's fonts are GDI's.
int newKindsCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic) {
    const int w = 64, h = 32;
    DcPicture pic;
    if (!pic.make(d2d, w, h)) { printf("FAIL no DC picture\n"); return 1; }
    const dirty::Box whole{0, 0, float(w), float(h)};
    bool painted = true;
    auto d2dPaint = [&](const std::vector<Item>& items) {
        std::vector<dirty::Box> boxes;
        for (auto& it : items) boxes.push_back(itemBox(pic.rt, dw, wic, it, w, h));
        g_texFrame++;
        painted = paintDc(pic.rt, dw, wic, pic.mem, pic.px, items, boxes, w, h, whole) && painted;
        GdiFlush();
        return std::vector<uint32_t>(pic.px, pic.px + size_t(w) * h);
    };
    Soft sw;
    sw.dc = CreateCompatibleDC(nullptr);
    auto softPaintAt = [&](const std::vector<Item>& items, int pw, int ph) {
        std::vector<uint32_t> px(size_t(pw) * ph);
        sw.px = px.data();
        sw.w = sw.fw = pw;
        sw.h = sw.fh = ph;
        sw.ox = sw.oy = 0;
        g_texFrame++;
        softPaint(sw, wic, items);
        return px;
    };
    auto softPaintList = [&](const std::vector<Item>& items) { return softPaintAt(items, w, h); };
    int failed = 0;
    auto expect = [&](bool ok, const char* what) {
        printf("%s %s\n", ok ? "pass" : "FAIL", what);
        failed += !ok;
    };
    auto at = [&](const std::vector<uint32_t>& px, int x, int y) { return px[size_t(y) * w + x]; };
    auto near8 = [](uint32_t a, uint32_t b) {
        for (int s = 0; s < 32; s += 8)
            if (std::abs(int((a >> s) & 0xFF) - int((b >> s) & 0xFF)) > 8) return false;
        return true;
    };
    // Both paths: the same key pixels, each as expected.
    auto both = [&](const std::vector<Item>& items, std::initializer_list<std::pair<POINT, uint32_t>> want, const char* what) {
        const auto a = d2dPaint(items), b = softPaintList(items);
        bool d2dOk = true, softOk = true;
        for (auto& [p, c] : want) {
            d2dOk = d2dOk && near8(at(a, p.x, p.y), c);
            softOk = softOk && near8(at(b, p.x, p.y), c);
            if (!near8(at(a, p.x, p.y), c) || !near8(at(b, p.x, p.y), c))
                printf("  at %ld,%ld: want %08X, Direct2D %08X, software %08X\n", p.x, p.y, c, at(a, p.x, p.y), at(b, p.x, p.y));
        }
        char line[200];
        snprintf(line, sizeof line, "%s (Direct2D %s, software %s)", what, d2dOk ? "ok" : "wrong", softOk ? "ok" : "wrong");
        expect(d2dOk && softOk, line);
    };

    // The calls: what each adds, and what each refuses.
    const float nan = std::nanf(""), tri[] = {0, 0, 1, 0, 0, 1};
    std::vector<float> many(130, 0.5f);
    const auto refused = listOf([&] {
        drawPoly(tri, 2, 0xFFFFFFFF);
        drawPoly(many.data(), 65, 0xFFFFFFFF);
        drawPoly(nullptr, 3, 0xFFFFFFFF);
        drawPoly(tri, 3, 0xFFFFFF00);
        const float bad[] = {0, 0, 1, nan, 0, 1};
        drawPoly(bad, 3, 0xFFFFFFFF);
        drawLine(0, 0, 1, nan, 0.1f, 0xFFFFFFFF);
        drawLine(0, 0, 1, 1, INFINITY, 0xFFFFFFFF);
        drawLine(0, 0, 1, 1, 0.1f, 0xFFFFFF00);
        drawTextFont("x", 0, 0, nan, 0xFFFFFFFF, 0, 1);
        drawTextFont(nullptr, 0, 0, 0.1f, 0xFFFFFFFF, 0, 1);
        drawImageAdd(0, 0, 0, 1, 1, 0x000000FF);  // no colour
        drawImageAdd(0, 0, 0, 1, 1, 0xFFFFFF00);  // no strength
        drawImageAdd(-1, 0, 0, 1, 1, 0xFFFFFFFF);
        drawImageAdd(0, nan, 0, 1, 1, 0xFFFFFFFF);
        drawImageAdd(0, 0, 0, 1, 0, 0xFFFFFFFF);
        drawImageAdd(0, 0, 0, 0, 1, 0xFFFFFFFF);
        // Finite, but infinity once times the window's size.
        const float huge[] = {0, 0, 1e38f, 0, 0, 1};
        drawPoly(huge, 3, 0xFFFFFFFF);
        drawLine(0, 0, -2e6f, 1, 0.1f, 0xFFFFFFFF);
        drawLine(0, 0, 1, 1, 1e7f, 0xFFFFFFFF);
        drawTextFont("x", 1e38f, 0, 0.1f, 0xFFFFFFFF, 0, 1);
        drawTextFont("x", 0, 0, 2e6f, 0xFFFFFFFF, 0, 1);
        drawImageAdd(0, 0, -1e38f, 1, 1, 0xFFFFFFFF);
        drawImageAdd(0, 0, 0, 1e38f, 1, 0xFFFFFFFF);
    });
    expect(refused.empty(), "bad input to drawPoly, drawLine, drawTextFont and drawImageAdd adds nothing (NaN, "
                            "infinity, past 1e6, and the rest)");
    const uint8_t one = 255, zero = 0;
    const auto marks = listOf([&] {
        beginMask(&one, 513, 1);
        beginMask(nullptr, 1, 1);
        beginMask(&one, 0, 1);
        beginMask(&one, 1, 1);
        endMask();
        drawTextFont("x", 0, 0, 0.1f, 0xFFFFFFFF, 0, 99);
        drawLine(0, 0, 1, 1, 0, 0xFFFFFFFF);
    });
    expect(marks.size() == 7 && marks[0].kind == MASK_ON_ && marks[0].mask.empty() && marks[1].mask.empty() &&
               marks[2].mask.empty() && marks[3].mask.size() == 1 && marks[4].kind == MASK_OFF_ && marks[5].font == 0 &&
               marks[6].kind == LINE_,
           "a refused beginMask leaves a marker; a font past 5 is font 0; a line 0 wide is drawn (a hairline)");
    const float tri2[] = {0, 0, 1, 0, 0, 0.9f};
    expect(!(listOf([&] { drawPoly(tri, 3, 0x00FF00FF); }) == listOf([&] { drawPoly(tri2, 3, 0x00FF00FF); })) &&
               !(listOf([&] { beginMask(&one, 1, 1); }) == listOf([&] { beginMask(&zero, 1, 1); })) &&
               !(listOf([&] { drawTextFont("x", 0, 0, 0.1f, 0xFFFFFFFF, 0, 1); }) ==
                 listOf([&] { drawTextFont("x", 0, 0, 0.1f, 0xFFFFFFFF, 0, 2); })),
           "lists differ by a polygon's points, a mask's grid or a text's font");

    // Shapes.
    both(listOf([&] { drawPoly(tri, 3, 0x00FF00FF); }), {{{4, 4}, 0xFF00FF00}, {{60, 28}, 0}},
         "drawPoly fills the triangle (0,0) (1,0) (0,1)");
    // A five-pointed star drawn in one stroke: even-odd leaves its middle, covered twice, empty.
    const float star[] = {0.5f, 0.05f, 0.7645f, 0.864f, 0.072f, 0.361f, 0.928f, 0.361f, 0.2355f, 0.864f};
    both(listOf([&] { drawPoly(star, 5, 0xFFFFFFFF); }), {{{32, 8}, 0xFFFFFFFF}, {{32, 16}, 0}, {{2, 2}, 0}},
         "drawPoly fills a crossed polygon even-odd");
    both(listOf([] { drawLine(0, 0.9f, 1, 0.9f, 0.1f, 0xFFFFFFFF); }), {{{60, 29}, 0xFFFFFFFF}, {{60, 20}, 0}},
         "drawLine draws a line 0.1 of the window high");
    // Thin lines in software (Wine): at least a pixel wide there, or a line between two rows of pixel centres misses
    // them all, and a thin diagonal comes out dotted.
    {
        const auto hair = softPaintList(listOf([] { drawLine(0, 0.5f, 1, 0.5f, 0, 0xFFFFFFFF); }));
        expect(std::count(hair.begin(), hair.end(), 0xFFFFFFFFu) == w &&
                   std::all_of(hair.begin() + 15 * w, hair.begin() + 16 * w, [](uint32_t c) { return c == 0xFFFFFFFF; }),
               "software: a line 0 wide on a row boundary is one whole row of pixels");
        const auto menu = softPaintAt(listOf([] { drawLine(0.3f, 0.5f, 0.7f, 0.5f, 0, 0xFFFFFFFF); }), 1280, 720);
        const auto lit = std::count(menu.begin(), menu.end(), 0xFFFFFFFFu);
        printf("  ViceMenu's hairline at 1280x720: %td pixels\n", lit);
        expect(lit == 512 && std::all_of(menu.begin() + 359 * 1280 + 384, menu.begin() + 359 * 1280 + 896,
                                         [](uint32_t c) { return c == 0xFFFFFFFF; }),
               "software: drawLine(0.3, 0.5, 0.7, 0.5, 0, white) at 1280x720 is row 359 from x 384 to 895");
        const auto diag = softPaintAt(listOf([] { drawLine(0.1f, 0.1f, 0.9f, 0.6f, 0.001f, 0xFFFFFFFF); }), 1280, 720);
        int gaps = 0;
        for (int x = 130; x < 1150; x++) {
            bool any = false;
            for (int y = 0; y < 720 && !any; y++) any = diag[size_t(y) * 1280 + x] != 0;
            gaps += !any;
        }
        printf("  a diagonal 0.001 wide at 1280x720: %d columns without a pixel\n", gaps);
        expect(gaps == 0, "software: a diagonal line 0.001 wide has a pixel in every column it crosses");
    }

    // Masks.
    const uint8_t zeros[4] = {0, 0, 0, 0}, ramp[2] = {0, 255};
    both(listOf([&] {
             beginMask(zeros, 2, 2);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
             endMask();
             drawRect(0, 0, 0.1f, 0.1f, 0xFF00FFFF);
         }),
         {{{32, 16}, 0}, {{2, 1}, 0xFFFF00FF}}, "a closed mask hides what is inside it; what comes after its endMask shows");
    both(listOf([&] {
             beginMask(ramp, 2, 1);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
             endMask();
         }),
         {{{0, 16}, 0}, {{31, 16}, 0x7B7B7B7B}, {{63, 16}, 0xFFFFFFFF}}, "a mask's grid is stretched smoothly over the window");
    both(listOf([&] {
             beginMask(zeros, 2, 2);
             beginMask(nullptr, 0, 0);  // refused: its endMask must not close the outer mask
             endMask();
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
             endMask();
         }),
         {{{32, 16}, 0}}, "a refused beginMask's endMask doesn't close the mask around it");
    both(listOf([&] {
             beginMask(zeros, 2, 2);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
         }),
         {{{32, 16}, 0}}, "a mask left open hides what follows it, and the paint still works");
    both(listOf([&] {
             endMask();
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
         }),
         {{{32, 16}, 0xFFFFFFFF}}, "an endMask without a beginMask does nothing");

    // B36: gradients and clips (64 x 32 window).
    both(listOf([&] { drawGradient(0, 0, 1, 1, 0xFF0000FF, 0x0000FFFF, 0, 0, 0); }),
         {{{32, 0}, 0xFFFB0004}, {{32, 16}, 0xFF7B0084}, {{32, 31}, 0xFF0400FB}}, "drawGradient fades from red at the top to blue at the bottom");
    both(listOf([&] { drawGradient(0, 0, 1, 1, 0xFF0000FF, 0x0000FFFF, 1, 0, 0); }),
         {{{0, 16}, 0xFFFD0002}, {{63, 16}, 0xFF0200FD}}, "drawGradient across fades from left to right");
    both(listOf([&] { drawGradient(0, 0, 1, 1, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0, 2.f / 32); }),
         {{{0, 16}, 0xFFFFFFFF}, {{1, 16}, 0xFFFFFFFF}, {{3, 16}, 0}, {{32, 16}, 0}}, "a line width draws only the outline, inside the rectangle");
    both(listOf([&] { drawGradient(0, 0, 1, 1, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0.25f, 0); }),
         {{{0, 0}, 0}, {{32, 16}, 0xFFFFFFFF}, {{63, 31}, 0}}, "a radius rounds the corners");
    both(listOf([&] {
             clipBegin(0, 0, 0.5f, 0.5f);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
             clipEnd();
             drawRect(0.75f, 0.75f, 0.25f, 0.25f, 0xFF00FFFF);
         }),
         {{{8, 8}, 0xFFFFFFFF}, {{40, 8}, 0}, {{8, 24}, 0}, {{60, 28}, 0xFFFF00FF}}, "a clip keeps what is drawn inside its rectangle; after its clipEnd all shows");
    both(listOf([&] {
             clipBegin(0, 0, 0.5f, 1);
             clipBegin(0.25f, 0, 0.75f, 1);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
             clipEnd();
             clipEnd();
         }),
         {{{8, 16}, 0}, {{20, 16}, 0xFFFFFFFF}, {{40, 16}, 0}}, "nested clips: only where both rectangles meet");
    both(listOf([&] {
             clipBegin(0, 0, 0.5f, 1);
             beginMask(zeros, 2, 2);
             clipEnd();  // closes the mask opened inside it too
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
         }),
         {{{40, 16}, 0xFFFFFFFF}, {{8, 16}, 0xFFFFFFFF}}, "a clipEnd closes a mask opened inside its clip");
    both(listOf([&] {
             clipEnd();
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
         }),
         {{{40, 16}, 0xFFFFFFFF}}, "a clipEnd without a clipBegin does nothing");
    both(listOf([&] {
             clipBegin(0, 0, 0.5f, 1);
             drawRect(0, 0, 1, 1, 0xFFFFFFFF);
         }),
         {{{8, 16}, 0xFFFFFFFF}, {{40, 16}, 0}}, "a clip left open clips what follows it, and the paint still works");

    // Additive images: a white picture.
    const std::wstring white = tempFile(L"vh-overlaytest-white.bmp");
    writeBmp(white.c_str(), 4, 4, 0xFFFFFF);
    const int tex = createTexture(utf8Of(white).c_str());
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             drawImageAdd(tex, 0, 0, 1, 1, 0xFF000080);
         }),
         {{{32, 16}, 0xFFFF0000}}, "drawImageAdd: white tinted 0xFF000080 over black is pure red");
    both(listOf([&] { drawImageAdd(tex, 0, 0, 1, 1, 0x00FF0080); }), {{{32, 16}, 0xFF00FF00}},
         "drawImageAdd: light on a transparent picture is opaque");
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             drawImageAdd(tex, 0.25f, 0, 0.5f, 1, 0x40404080);
             drawRect(0.9f, 0, 0.1f, 1, 0xFF000080);  // drawn after it, still with Direct2D
         }),
         {{{32, 16}, 0xFF404040}, {{4, 16}, 0xFF000000}, {{60, 16}, 0xFF800000}},
         "drawImageAdd adds once, only over its rectangle, and drawing goes on after it");
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             drawImageAdd(tex, 0, 0, 1, 1, 0x404040FF);
         }),
         {{{32, 16}, 0xFF7F7F7F}}, "drawImageAdd: strength 0xFF about doubles");
    // A run of them ends and begins Direct2D's drawing once; another item between two runs makes two.
    const int rounds0 = g_addRounds;
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             for (int i = 0; i < 3; i++) drawImageAdd(tex, 0, 0, 1, 1, 0x40404080);
         }),
         {{{32, 16}, 0xFFC0C0C0}}, "three drawImageAdd over the same pixels add up three times");
    const int rounds1 = g_addRounds;
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             drawImageAdd(tex, 0, 0, 1, 1, 0x40404080);
             drawRect(0, 0, 1, 1, 0xFF000080);
             drawImageAdd(tex, 0, 0, 1, 1, 0x40404080);
         }),
         {{{32, 16}, 0xFFE06060}}, "drawImageAdd, a rectangle over it, drawImageAdd: each in its order");
    printf("  EndDraw/BeginDraw round trips: %d for three in a row, %d with a rectangle between\n", rounds1 - rounds0,
           g_addRounds - rounds1);
    expect(rounds1 - rounds0 == 1 && g_addRounds - rounds1 == 2,
           "drawImageAdd: a run of them costs one EndDraw/BeginDraw round trip");
    both(listOf([&] {
             drawRect(0, 0, 1, 1, 0x000000FF);
             beginMask(&one, 1, 1);
             drawImageAdd(tex, 0, 0, 1, 1, 0xFFFFFFFF);
             endMask();
         }),
         {{{32, 16}, 0xFF000000}}, "drawImageAdd inside a mask draws nothing");

    // Text in other fonts (Direct2D): 0 and an unknown font are drawText's pixels; 1 and 4 differ, each drawn.
    const auto plain = d2dPaint(listOf([] { drawText("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0); }));
    const auto f0 = d2dPaint(listOf([] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, 0); }));
    const auto f99 = d2dPaint(listOf([] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, 99); }));
    const auto f1 = d2dPaint(listOf([] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, 1); }));
    const auto f4 = d2dPaint(listOf([] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, 4); }));
    auto lit = [](const std::vector<uint32_t>& px) { return std::count_if(px.begin(), px.end(), [](uint32_t c) { return c >> 24; }); };
    expect(f0 == plain && f99 == plain && f1 != f4 && lit(f1) > 20 && lit(f4) > 20,
           "drawTextFont: font 0 and font 99 draw as drawText, fonts 1 and 4 differ");
    expect(softPaintList(listOf([] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, 0); })) ==
               softPaintList(listOf([] { drawText("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0); })),
           "drawTextFont: font 0 draws as drawText in software too");
    expect(painted, "every Direct2D paint above succeeded");
    DeleteDC(sw.dc);
    DeleteFileW(white.c_str());
    return failed;
}

// preloadTextures and releaseTexture.
int texturesCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic, const wchar_t* image) {
    int failed = 0;
    auto expect = [&](bool ok, const char* what) {
        printf("%s %s\n", ok ? "pass" : "FAIL", what);
        failed += !ok;
    };
    auto tex = [](int id) -> Texture& { return g_textures[id]; };  // read under g_texLock below
    auto waitFor = [](auto done) {
        for (ULONGLONG end = GetTickCount64() + 5000; GetTickCount64() < end; Sleep(5)) {
            std::lock_guard<std::mutex> lock(g_texLock);
            if (done()) return true;
        }
        return false;
    };
    const int bad = 1 << 20;
    preloadTextures(nullptr, 1);
    preloadTextures(&bad, 1);
    const int neg = -1;
    preloadTextures(&neg, 1);
    preloadTextures(&bad, 0);
    expect(!g_preloadThread, "preloadTextures with no valid id starts no worker");

    DcPicture pic;
    if (!pic.make(d2d, 64, 32)) { printf("FAIL no DC picture\n"); return 1; }
    const dirty::Box whole{0, 0, 64, 32};
    auto paintImage = [&](int id) {
        const auto items = listOf([&] { drawImage(id, 0, 0, 1, 1, 1.f); });
        std::vector<dirty::Box> boxes;
        for (auto& it : items) boxes.push_back(itemBox(pic.rt, dw, wic, it, 64, 32));
        g_texFrame++;
        const bool ok = paintDc(pic.rt, dw, wic, pic.mem, pic.px, items, boxes, 64, 32, whole);
        GdiFlush();
        return ok ? std::vector<uint32_t>(pic.px, pic.px + 64 * 32) : std::vector<uint32_t>();
    };

    // Preloaded on the worker, then drawn without decoding again: the file is gone by then.
    const std::wstring a = tempFile(L"vh-overlaytest-preload-a.png"), b = tempFile(L"vh-overlaytest-preload-b.png");
    CopyFileW(image, a.c_str(), FALSE);
    CopyFileW(image, b.c_str(), FALSE);
    const int ida = createTexture(utf8Of(a).c_str()), idb = createTexture(utf8Of(b).c_str());
    preloadTextures(&ida, 1);
    const bool loaded = waitFor([&] { return tex(ida).cpu && !tex(ida).loading; });
    HANDLE worker = g_preloadThread;
    preloadTextures(&ida, 1);
    bool again;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        again = g_preloadThread == worker && g_preloadQueue.empty() && !tex(ida).loading;
    }
    expect(loaded && worker && again, "preloadTextures decodes on one worker; asked again, it has nothing to do");
    DeleteFileW(a.c_str());
    const auto drawnA = paintImage(ida);
    expect(!drawnA.empty() && drawnA[16 * 64 + 32] >> 24 && tex(ida).bitmap && !tex(ida).cpu,
           "a preloaded texture is drawn from its preloaded pixels, which then go");

    // Released: freed by the overlay thread's next pass, drawn the same when drawn again.
    const auto drawnB = paintImage(idb);
    releaseTexture(idb);
    releaseTexture(-1);
    releaseTexture(bad);
    tendTextures(nullptr);
    const bool freed = !tex(idb).bitmap && !tex(idb).cpu && !tex(idb).drop;
    expect(freed && !drawnB.empty() && paintImage(idb) == drawnB && createTexture(utf8Of(b).c_str()) == idb,
           "releaseTexture frees a texture; drawn again it is decoded again, the same; its path keeps its id");
    preloadTextures(&idb, 1);
    releaseTexture(idb);  // while it may still be decoding: the release wins
    waitFor([&] { return !tex(idb).loading; });
    tendTextures(nullptr);
    expect(!tex(idb).cpu && !tex(idb).bitmap, "a texture released while it preloads ends up released");

    // Pictures from memory: createTextureFromPixels draws the pixels it was given; setTexturePixels replaces them from
    // the next draw (any size); bad input and ids it didn't make are refused.
    auto red = [](uint32_t p) { return ((p >> 16) & 0xFF) > 200 && ((p >> 8) & 0xFF) < 60 && (p & 0xFF) < 60; };
    auto blue = [](uint32_t p) { return (p & 0xFF) > 200 && ((p >> 16) & 0xFF) < 60 && ((p >> 8) & 0xFF) < 60; };
    const std::vector<uint32_t> reds(64 * 32, 0xFFFF0000u), blues(16 * 8, 0xFF0000FFu);
    const int idp = createTextureFromPixels(reds.data(), 64, 32);
    const auto drawnRed = paintImage(idp);
    expect(idp >= 0 && !drawnRed.empty() && red(drawnRed[16 * 64 + 32]), "createTextureFromPixels: drawn from the pixels given");
    const bool swapped = setTexturePixels(idp, blues.data(), 16, 8) == TRUE;
    const auto drawnBlue = paintImage(idp);
    expect(swapped && !drawnBlue.empty() && blue(drawnBlue[16 * 64 + 32]), "setTexturePixels: new pixels (another size) from the next draw");
    int gw = 0, gh = 0;
    const auto glow = texturePixels(wic, idp, &gw, &gh);
    expect(glow && gw == 16 && gh == 8 && blue((*glow)[0]) && !tex(idp).failed,
           "drawImageAdd (a glow) of a texture from pixels uses its pixels, the newest");
    expect(createTextureFromPixels(nullptr, 4, 4) == -1 && createTextureFromPixels(reds.data(), 0, 4) == -1 &&
               createTextureFromPixels(reds.data(), 4, 9000) == -1 && setTexturePixels(ida, reds.data(), 64, 32) == FALSE &&
               setTexturePixels(-1, reds.data(), 64, 32) == FALSE && setTexturePixels(bad, reds.data(), 64, 32) == FALSE,
           "bad pixels and sizes are refused, and setTexturePixels only takes a texture made from pixels");

    // A cap on the work queued, and preloaded pixels count against kDecodedMax: past it, tendTextures lets them go.
    std::vector<std::wstring> copies;
    std::vector<int> ids;
    for (int i = 0; i < 80; i++) {
        copies.push_back(tempFile((L"vh-overlaytest-preload-" + std::to_wstring(i) + L".png").c_str()));
        CopyFileW(image, copies.back().c_str(), FALSE);
        ids.push_back(createTexture(utf8Of(copies.back()).c_str()));
    }
    preloadTextures(ids.data(), int(ids.size()));
    size_t queued;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        queued = std::count_if(ids.begin(), ids.end(), [&](int id) { return tex(id).loading || tex(id).cpu; });
    }
    const bool done = waitFor([&] { return std::none_of(ids.begin(), ids.end(), [&](int id) { return tex(id).loading; }); });
    tendTextures(nullptr);
    size_t kept;
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        kept = std::count_if(g_textures.begin(), g_textures.end(), [](const Texture& t) { return t.bitmap || t.cpu; });
    }
    printf("  %zu of %zu queued, %zu kept after the pass\n", queued, ids.size(), kept);
    expect(queued > 0 && queued <= kDecodedMax && done && kept <= kDecodedMax,
           "preloads in flight are capped, and preloaded pixels are let go past the decoded-image limit");

    // Stopped (a reload), the worker is gone; a later preload starts it again; stopped at the end (shutdown).
    overlayPreloadStop();
    const bool stopped = !g_preloadThread;
    releaseTexture(ids[0]);
    tendTextures(nullptr);
    preloadTextures(&ids[0], 1);
    const bool restarted = g_preloadThread != nullptr && waitFor([&] { return !tex(ids[0]).loading; });
    overlayPreloadStop();
    expect(stopped && restarted && !g_preloadThread, "the worker stops and joins, and starts again when needed");
    for (auto& c : copies) DeleteFileW(c.c_str());
    DeleteFileW(b.c_str());
    return failed;
}

// ViceMenu's Lua drawing (vh.draw, row A1) through this overlay: examples/hud runs one frame through menu/luahost.cpp
// with a game whose drawing calls are the overlay's own, and the list is painted to lua-hud.png beside the output.
struct OverlayGame : lh::Game {
    bool native(uint64_t, const uint64_t*, int, uint64_t* ret, std::string*) override {
        for (int i = 0; i < 4; i++) ret[i] = 0;  // no player ped: the HUD says "On foot"
        return true;
    }
    std::vector<std::string> notes;
    void notify(const std::string& s) override { notes.push_back(s); }
    void log(const std::string& s) override { notes.push_back(s); }
    bool spawn(lh::ModelKind, uint64_t, Vector3, float, Entity*) override { return false; }
    bool modelInfo(uint64_t, std::string*, lh::ModelKind*) override { return false; }
    bool findModel(const std::string&, uint64_t*, lh::ModelKind*) override { return false; }
    std::vector<uint32_t> parts(Entity, bool* full) override { return *full = false, std::vector<uint32_t>{}; }
    bool addPart(Entity, uint32_t) override { return false; }
    bool removePart(Entity, uint32_t) override { return false; }
    bool changeModel(uint64_t) override { return false; }
    bool backToOwn() override { return false; }
    uint64_t session() override { return 1; }
    uint64_t ticks() override { return GetTickCount64(); }
    uint32_t version() override { return 0x000C00; }
    void drawRect(float x, float y, float w, float h, uint32_t c) override { ::drawRect(x, y, w, h, c); }
    void drawLine(float x1, float y1, float x2, float y2, float wd, uint32_t c) override { ::drawLine(x1, y1, x2, y2, wd, c); }
    void drawPoly(const float* xy, int n, uint32_t c) override { ::drawPoly(xy, n, c); }
    void drawText(const std::string& s, float x, float y, float size, uint32_t c, int align, int font) override {
        ::drawTextFont(s.c_str(), x, y, size, c, align, font);
    }
    void drawImage(int id, float x, float y, float w, float h, float o) override { ::drawImage(id, x, y, w, h, o); }
    float textWidth(const std::string& s, float size) override { return getTextWidth(s.c_str(), size); }
    int texture(const std::wstring& path) override { return createTexture(utf8Of(path).c_str()); }
    bool pad(VhPad*) override { return false; }
    bool mouse(float*, float*, bool*, int*) override { return false; }
    void block(uint32_t, int) override {}
    int emit(const std::string&, const std::string&) override { return -1; }
};

// Paints LIST at 1280x720 into PX (0xAARRGGBB) and, when OUT is given, to that PNG. False when anything failed.
bool renderList(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic, const std::vector<Item>& list,
                const std::wstring& out, std::vector<uint32_t>& px) {
    const int w = 1280, h = 720;
    IWICBitmap* target = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    if (FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(
            target, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            &rt)))
        return false;
    rt->BeginDraw();
    paint(rt, dw, wic, list, w, h);
    bool ok = SUCCEEDED(rt->EndDraw());
    if (!out.empty()) {
        IWICStream* stream = nullptr;
        IWICBitmapEncoder* enc = nullptr;
        IWICBitmapFrameEncode* frame = nullptr;
        ok = ok && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(out.c_str(), GENERIC_WRITE)) &&
             SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
             SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
             SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(target, nullptr)) &&
             SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
        if (frame) frame->Release();
        if (enc) enc->Release();
        if (stream) stream->Release();
    }
    px.assign(size_t(w) * h, 0);
    WICRect all{0, 0, w, h};
    ok = ok && SUCCEEDED(target->CopyPixels(&all, w * 4, static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data())));
    rt->Release();
    target->Release();
    return ok;
}

// ViceMenu's page in each of theme.h's five layouts, to menu-<layout>.png in DIR: the panel and the highlighted row
// are where the layout says, in the theme's colours; then the same page with a theme file's accent.
// A 4 x 2 GIF of four frames (tests/animtest.cpp checks the same ways of drawing frames over each other): frame 0 all
// red (100 ms, left); 1 a green column at x 1 (200 ms, then cleared); 2 blue at x 2 and a transparent pixel at x 3 (a
// delay of 1/100 s, so 100 ms; then put back); 3 one transparent pixel (300 ms). Its NETSCAPE2.0 count is 1: it plays
// twice. Made by hand (a clear code before every two pixels keeps every code 3 bits), and checked against Pillow.
const unsigned char kAnimGif[] = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x04, 0x00, 0x02, 0x00, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00,
    0x00, 0xFF, 0x00, 0x00, 0x00, 0xFF, 0x21, 0xFF, 0x0B, 0x4E, 0x45, 0x54, 0x53, 0x43, 0x41, 0x50, 0x45, 0x32, 0x2E,
    0x30, 0x03, 0x01, 0x01, 0x00, 0x00, 0x21, 0xF9, 0x04, 0x04, 0x0A, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00,
    0x04, 0x00, 0x02, 0x00, 0x00, 0x02, 0x05, 0x4C, 0x98, 0x30, 0x61, 0x52, 0x00, 0x21, 0xF9, 0x04, 0x08, 0x14, 0x00,
    0x00, 0x00, 0x2C, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x02, 0x02, 0x94, 0x0A, 0x00, 0x21, 0xF9,
    0x04, 0x0D, 0x01, 0x00, 0x00, 0x00, 0x2C, 0x02, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x02, 0x03, 0x1C,
    0x38, 0x14, 0x00, 0x21, 0xF9, 0x04, 0x01, 0x1E, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3B
};

// createFont and getTextWidthFont, animated GIFs, drawImageFrame and getImageInfo, on a 64 x 32 picture through both
// paint paths.
int fontsAndFramesCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic) {
    const int w = 64, h = 32;
    DcPicture pic;
    if (!pic.make(d2d, w, h)) { printf("FAIL no DC picture\n"); return 1; }
    const dirty::Box whole{0, 0, float(w), float(h)};
    bool painted = true;
    auto d2dPaint = [&](const std::vector<Item>& items) {
        std::vector<dirty::Box> boxes;
        for (auto& it : items) boxes.push_back(itemBox(pic.rt, dw, wic, it, w, h));
        g_texFrame++;
        painted = paintDc(pic.rt, dw, wic, pic.mem, pic.px, items, boxes, w, h, whole) && painted;
        GdiFlush();
        return std::vector<uint32_t>(pic.px, pic.px + size_t(w) * h);
    };
    Soft sw;
    sw.dc = CreateCompatibleDC(nullptr);
    auto softPaintList = [&](const std::vector<Item>& items) {
        std::vector<uint32_t> px(size_t(w) * h);
        sw.px = px.data();
        sw.w = sw.fw = w;
        sw.h = sw.fh = h;
        sw.ox = sw.oy = 0;
        g_texFrame++;
        softPaint(sw, wic, items);
        return px;
    };
    int failed = 0;
    auto expect = [&](bool ok, const char* what) {
        printf("%s %s\n", ok ? "pass" : "FAIL", what);
        failed += !ok;
    };
    auto tex = [](int id) -> Texture& { return g_textures[id]; };
    // Within 24 of 255 per channel: Direct2D's linear filtering takes about 3% from the next block at a block's middle.
    auto near24 = [](uint32_t a, uint32_t b) {
        for (int s = 0; s < 32; s += 8)
            if (std::abs(int((a >> s) & 0xFF) - int((b >> s) & 0xFF)) > 24) return false;
        return true;
    };
    // The GIF stretched over the picture: each of its pixels is a 16 x 16 block; look at the blocks' middles.
    constexpr uint32_t R = 0xFFFF0000u, G = 0xFF00FF00u, B = 0xFF0000FFu, O = 0;
    const uint32_t want[4][4] = {{R, R, R, R}, {R, G, R, R}, {R, O, B, R}, {R, O, R, R}};
    auto shows = [&](const std::vector<uint32_t>& px, int frame) {
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 4; ++x)
                if (!near24(px[size_t(8 + 16 * y) * w + 8 + 16 * x], want[frame][x])) return false;
        return true;
    };

    const std::wstring gifPath = tempFile(L"vh-overlaytest-anim.gif");
    if (FILE* f = _wfopen(gifPath.c_str(), L"wb")) {
        fwrite(kAnimGif, 1, sizeof kAnimGif, f);
        fclose(f);
    }
    const int gif = createTexture(utf8Of(gifPath).c_str());
    int iw = 0, ih = 0, frames = 0, ms = 0;
    const bool told = getImageInfo(gif, &iw, &ih, &frames, &ms) == TRUE;
    printf("  getImageInfo before it was drawn: %d x %d, %d frames, %d ms\n", iw, ih, frames, ms);
    expect(gif >= 0 && told && iw == 4 && ih == 2 && frames == 4 && ms == 700 && !tex(gif).bitmap,
           "getImageInfo reads an animated GIF's header before it is drawn: 4 x 2, 4 frames, 700 ms (a 1/100 s delay "
           "lasts 100 ms), nothing decoded");
    expect(tex(gif).info && tex(gif).info->loops == 2, "a NETSCAPE2.0 count of 1 plays twice, as browsers play it");
    bool d2dFrames = true, softFrames = true;
    for (int f = 0; f < 4; ++f) {
        const auto items = listOf([&] { drawImageFrame(gif, f, 0, 0, 1, 1, 1.f); });
        const bool a = shows(d2dPaint(items), f), b = shows(softPaintList(items), f);
        if (!a) printf("  Direct2D: frame %d is not as the file draws it\n", f);
        if (!b) printf("  software: frame %d is not as the file draws it\n", f);
        d2dFrames = d2dFrames && a;
        softFrames = softFrames && b;
    }
    expect(d2dFrames && softFrames, "drawImageFrame: each frame drawn over the ones before it as browsers show them "
                                    "(left, cleared, put back, a transparent pixel), on both paint paths");
    expect(shows(d2dPaint(listOf([&] { drawImageFrame(gif, 5, 0, 0, 1, 1, 1.f); })), 1) &&
               listOf([&] { drawImageFrame(gif, -1, 0, 0, 1, 1, 1.f); }).empty(),
           "drawImageFrame past the last frame counts round again (5 is 1); a negative frame draws nothing");
    {
        std::lock_guard<std::mutex> lock(g_texLock);
        expect(tex(gif).bitmap && tex(gif).more.size() == 3 && tex(gif).more[0] && !tex(gif).cpu &&
                   !tex(gif).framePx[2] && tex(gif).framePx.size() == 4,
               "Direct2D keeps a bitmap per frame drawn, and lets go of that frame's pixels");
    }

    // Playing: frame 0 until it was decoded; then it starts at the next drawImage and goes by the clock.
    auto frameOf = [&] { return listOf([&] { drawImage(gif, 0, 0, 1, 1, 1.f); }).at(0).font; };
    g_textures[gif].start = 0;
    const int first = frameOf();
    const ULONGLONG started = g_textures[gif].start;
    g_textures[gif].start = GetTickCount64() - 150;
    const int later = frameOf();
    g_textures[gif].start = GetTickCount64() - 350;
    const int third = frameOf();
    g_textures[gif].start = GetTickCount64() - 750;
    const int round2 = frameOf();
    g_textures[gif].start = GetTickCount64() - 1500;
    const int last = frameOf();
    g_textures[gif].start = GetTickCount64() - 86400000;
    const int dayLater = frameOf();
    printf("  drawImage's frame: %d at the start, %d at 150 ms, %d at 350 ms, %d at 750 ms, %d at 1500 ms, %d a day on\n",
           first, later, third, round2, last, dayLater);
    expect(started && first == 0 && later == 1 && third == 2 && round2 == 0 && last == 3 && dayLater == 3,
           "drawImage plays it from its first draw: each frame for its delay, round again, and after its two plays it "
           "stays on its last frame");
    g_textures[gif].start = GetTickCount64() - 150;
    const auto now1 = listOf([&] { drawImage(gif, 0, 0, 1, 1, 1.f); });
    const auto now2 = listOf([&] { drawImage(gif, 0, 0, 1, 1, 1.f); });
    g_textures[gif].start = GetTickCount64() - 350;
    const auto now3 = listOf([&] { drawImage(gif, 0, 0, 1, 1, 1.f); });
    expect(now1 == now2 && !(now2 == now3),
           "the same frame draws the same item (no repaint); a new frame is a changed item (its box is repainted)");
    const auto addItems = listOf([&] { drawImageAdd(gif, 0, 0, 1, 1, 0xFFFFFF80u); });
    int pw = 0, ph = 0;
    const auto glow = texturePixels(wic, gif, &pw, &ph, 2);
    expect(addItems.size() == 1 && addItems[0].font == 2 && glow && pw == 4 && ph == 2 && (*glow)[2] == B &&
               (*glow)[1] == 0 && (*glow)[3] == R,
           "drawImageAdd plays it too, from that frame's pixels (decoded again, as Direct2D had let them go)");

    // Released, then preloaded: all frames on the worker, drawn from them.
    releaseTexture(gif);
    tendTextures(&sw);
    expect(!tex(gif).bitmap && tex(gif).more.empty() && tex(gif).framePx.empty() && tex(gif).info,
           "releaseTexture lets go of every frame; what it plays stays known");
    preloadTextures(&gif, 1);
    bool loaded = false;
    for (ULONGLONG end = GetTickCount64() + 5000; !loaded && GetTickCount64() < end; Sleep(5)) {
        std::lock_guard<std::mutex> lock(g_texLock);
        loaded = tex(gif).framePx.size() == 4 && !tex(gif).loading;
    }
    expect(loaded && shows(d2dPaint(listOf([&] { drawImageFrame(gif, 3, 0, 0, 1, 1, 1.f); })), 3),
           "preloadTextures decodes every frame of an animated GIF; drawn from them");

    // Other application blocks before NETSCAPE2.0 (XMP, ICC profiles, content credentials: a file that passed through
    // an editor or an upload often has them): the loop count is still found. Here an XMP block and a C2PA one, with a
    // count of 0 (forever) and of 1 (twice).
    auto withBlocks = [&](const wchar_t* name, unsigned char count) {
        std::vector<unsigned char> g(kAnimGif, kAnimGif + 25);  // header and colours
        const unsigned char xmp[] = {0x21, 0xFF, 0x0B, 'X', 'M', 'P', ' ', 'D', 'a', 't', 'a', 'X', 'M', 'P', 0x02, 'h', 'i', 0x00};
        const unsigned char c2pa[] = {0x21, 0xFF, 0x0B, 'C', '2', 'P', 'A', '_', 'G', 'I', 'F', 0x01, 0x00, 0x00, 0x01, 0x07, 0x00};
        g.insert(g.end(), xmp, xmp + sizeof xmp);
        g.insert(g.end(), c2pa, c2pa + sizeof c2pa);
        g.insert(g.end(), kAnimGif + 25, kAnimGif + sizeof kAnimGif);
        g[sizeof xmp + sizeof c2pa + 41] = count;  // the NETSCAPE2.0 count's low byte, moved along by the two blocks
        const std::wstring path = tempFile(name);
        if (FILE* f = _wfopen(path.c_str(), L"wb")) {
            fwrite(g.data(), 1, g.size(), f);
            fclose(f);
        }
        const int id = createTexture(utf8Of(path).c_str());
        int n = 0;
        const bool read = getImageInfo(id, nullptr, nullptr, &n, nullptr) == TRUE && n == 4;
        std::lock_guard<std::mutex> lock(g_texLock);
        const int loops = read && tex(id).info ? tex(id).info->loops : -9;
        DeleteFileW(path.c_str());
        return loops;
    };
    const int forever = withBlocks(L"vh-overlaytest-blocks0.gif", 0), twice = withBlocks(L"vh-overlaytest-blocks1.gif", 1);
    printf("  with XMP and C2PA blocks first: a count of 0 plays %d times (0: forever), a count of 1 %d times\n", forever,
           twice);
    expect(forever == 0 && twice == 2, "the loop count is found behind other application blocks (XMP, C2PA)");

    // A still picture, and ids that aren't pictures.
    const std::wstring white = tempFile(L"vh-overlaytest-still.bmp");
    writeBmp(white.c_str(), 6, 3, 0xFFFFFF);
    const int still = createTexture(utf8Of(white).c_str());
    int sw6 = 0, sh3 = 0, one = 0, none = -1;
    expect(getImageInfo(still, &sw6, &sh3, &one, &none) == TRUE && sw6 == 6 && sh3 == 3 && one == 1 && none == 0 &&
               getImageInfo(still, nullptr, nullptr, nullptr, nullptr) == TRUE && getImageInfo(-1, &sw6, 0, 0, 0) == FALSE &&
               getImageInfo(1 << 20, &sw6, 0, 0, 0) == FALSE,
           "getImageInfo of a still picture: its size, 1 frame, 0 ms; NULL pointers are fine; not a texture: FALSE");
    expect(listOf([&] { drawImage(still, 0, 0, 1, 1, 1.f); }).at(0).font == 0 &&
               d2dPaint(listOf([&] { drawImageFrame(still, 3, 0, 0, 1, 1, 1.f); })) ==
                   d2dPaint(listOf([&] { drawImage(still, 0, 0, 1, 1, 1.f); })),
           "a still picture is frame 0, and drawImageFrame draws it as drawImage");
    const std::wstring oneFrame = tempFile(L"vh-overlaytest-one.gif");
    if (FILE* f = _wfopen(oneFrame.c_str(), L"wb")) {  // the same GIF cut after its first frame
        const unsigned char end = 0x3B;
        fwrite(kAnimGif, 1, 13 + 12 + 19 + 8 + 10 + 8, f);  // header, colours, NETSCAPE2.0, frame 0
        fwrite(&end, 1, 1, f);
        fclose(f);
    }
    const int single = createTexture(utf8Of(oneFrame).c_str());
    int f1 = 0;
    expect(getImageInfo(single, nullptr, nullptr, &f1, nullptr) == TRUE && f1 == 1 &&
               shows(d2dPaint(listOf([&] { drawImage(single, 0, 0, 1, 1, 1.f); })), 0),
           "a GIF of one frame is a still picture, drawn as before");

    // Fonts. Georgia is font 5; the same font from its file, or by its name, draws the same pixels.
    wchar_t fonts[MAX_PATH];
    GetWindowsDirectoryW(fonts, MAX_PATH);
    const std::string georgia = utf8Of(std::wstring(fonts) + L"\\Fonts\\georgia.ttf");
    const int fromFile = createFont(georgia.c_str(), 0, FALSE);
    const int byName = createFont("Georgia", 0, FALSE), byNameLower = createFont("georgia", 400, FALSE);
    const int bold = createFont("Georgia", 700, FALSE), italic = createFont("Georgia", 0, TRUE);
    printf("  createFont: Georgia's file %d, by name %d (%d lowercase), bold %d, italic %d\n", fromFile, byName,
           byNameLower, bold, italic);
    expect(fromFile >= 64 && createFont(georgia.c_str(), 0, FALSE) == fromFile && byName >= 64 && byName != fromFile &&
               byNameLower == byName && bold >= 64 && bold != byName && italic >= 64 && italic != bold,
           "createFont: a font file and an installed family each get a number, the same one again for the same font "
           "(any case), another for another weight or italic");
    auto text = [&](int font) { return listOf([&] { drawTextFont("Hamburg", 0, 0, 0.6f, 0xFFFFFFFF, 0, font); }); };
    auto lit = [](const std::vector<uint32_t>& px) { return std::count_if(px.begin(), px.end(), [](uint32_t c) { return c >> 24; }); };
    const auto g5 = d2dPaint(text(5)), gFile = d2dPaint(text(fromFile)), gName = d2dPaint(text(byName));
    const auto gBold = d2dPaint(text(bold)), gItalic = d2dPaint(text(italic)), g0 = d2dPaint(text(0));
    expect(lit(g5) > 20 && gFile == g5 && gName == g5, "Direct2D: Georgia from its file and by its name draws as font 5");
    expect(lit(gBold) > lit(g5) && gItalic != g5 && gBold != g5, "Direct2D: bold has more ink, italic differs");
    expect(softPaintList(text(fromFile)) == softPaintList(text(5)) && softPaintList(text(byName)) == softPaintList(text(5)) &&
               softPaintList(text(bold)) != softPaintList(text(5)),
           "software (GDI): Georgia from its file and by its name draws as font 5, bold differs");
    expect(text(127).at(0).font == 0 && d2dPaint(text(127)) == g0 && text(63).at(0).font == 0,
           "a font number createFont didn't give draws as font 0");
    const float wFile = textWidthPx(L"Hamburg", 0.5f, 100, false, fromFile), w5 = textWidthPx(L"Hamburg", 0.5f, 100, false, 5);
    const float w0 = textWidthPx(L"Hamburg", 0.5f, 100, false, 0), sFile = textWidthPx(L"Hamburg", 0.5f, 100, true, fromFile);
    const float s5 = textWidthPx(L"Hamburg", 0.5f, 100, true, 5);
    printf("  widths at 50 px: Georgia's file %.1f, font 5 %.1f, font 0 %.1f; GDI %.0f and %.0f\n", wFile, w5, w0, sFile, s5);
    expect(wFile > 0 && wFile == w5 && w0 != w5 && sFile == s5 && getTextWidthFont("W", 0.5f, fromFile) == 0,
           "getTextWidthFont measures in that font (DirectWrite and GDI); 0 without a game window, as getTextWidth");
    expect(createFont("No Such Family Here", 0, FALSE) == -1 && createFont(utf8Of(white).c_str(), 0, FALSE) == -1 &&
               createFont(utf8Of(gifPath).c_str(), 0, FALSE) == -1 && createFont(nullptr, 0, FALSE) == -1 &&
               createFont("", 0, FALSE) == -1,
           "createFont refuses a family Windows doesn't have, files that aren't fonts, and no name");
    // A family name GDI knows and DirectWrite files under another family: Arial Black is Arial at weight 900.
    const int arialBlack = createFont("Arial Black", 0, FALSE), arial900 = createFont("Arial", 900, FALSE);
    const int arial = createFont("Arial", 0, FALSE);
    if (arialBlack < 0) {
        printf("  (no Arial Black on this Windows: skipped)\n");
    } else {
        const auto black = d2dPaint(text(arialBlack)), heavy = d2dPaint(text(arial900)), plainArial = d2dPaint(text(arial));
        expect(black == heavy && lit(black) > lit(plainArial) && softPaintList(text(arialBlack)) != softPaintList(text(arial)),
               "\"Arial Black\" by name draws as Arial at weight 900 (Direct2D), and heavier than Arial on both paths");
    }
    int made = 0;
    for (int weight = 101; weight < 400 && createFont("Georgia", weight, FALSE) >= 0; ++weight) ++made;
    size_t count = 0;
    {
        std::lock_guard<std::mutex> lock(g_fontLock);  // let go before createFont, which takes it
        count = g_ownFonts.size();
    }
    printf("  fonts made: %zu (%d in the loop)\n", count, made);
    expect(count == size_t(kOwnFontMax) && createFont("Georgia", 450, FALSE) == -1 &&
               createFont("Georgia", 0, FALSE) == byName,
           "at most 64 fonts: then -1 for a new one, while those made keep their numbers");
    expect(painted, "every Direct2D paint above succeeded");
    DeleteDC(sw.dc);
    DeleteFileW(gifPath.c_str());
    DeleteFileW(white.c_str());
    DeleteFileW(oneFrame.c_str());
    return failed;
}

int menuLayoutsCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic, const std::wstring& dir) {
    vm::menuTextWidth = +[](const char* s, float size) { return textWidthPx(wide(s), size, 720, false) / 1280; };
    vm::MenuView view;
    view.title = "Player", view.count = "3 / 12";
    for (int i = 0; i < 12; i++) {
        vm::MenuRow r;
        r.label = "Row " + std::to_string(i + 1), r.selected = i == 2;
        r.right = i % 3 == 0 ? "ON" : i % 3 == 1 ? "< Normal >" : ">";
        r.on = i % 3 == 0;
        r.badge = i == 2 ? "NEW" : i == 4 ? "EXPERIMENTAL" : "";
        view.rows.push_back(r);
    }
    view.help = {"You take no damage until you turn it off.", "Saved in ViceMenu.ini."};
    view.hints = {"Up/Down or d-pad: move", "Enter or \xE2\x9C\x95: select"};  // a PlayStation pad's button
    bool ok = true;
    auto check = [&](const vm::Theme& t, const vm::Layout& l, const std::wstring& png) {
        overlayBeginFrame();
        drawRect(0, 0, 1, 1, 0x000000FF);  // stands in for the game
        vm::drawMenu(t, l, -1, view);
        const std::vector<Item> list = g_building;
        std::vector<uint32_t> px;
        const bool drawn = renderList(d2d, dw, wic, list, png, px);
        auto at = [&](float x, float y) { return px[size_t(y * 720) * 1280 + size_t(x * 1280)] & 0xFFFFFF; };
        const float selY = l.y + l.head + l.row * 3 + l.row / 2;  // the title row, two rows, then the highlighted one
        const bool sel = drawn && at(l.x + l.w * 0.6f, selY) == (t.accent >> 8);
        const bool outside = drawn && at(l.x + l.w + 0.01f > 0.99f ? l.x - 0.01f : l.x + l.w + 0.01f, selY) == 0;
        printf("%s menu: layout %s, the highlighted row in the accent where the layout puts it; nothing beside it (%ls)\n",
               sel && outside ? "pass" : "FAIL", l.name, png.c_str());
        ok = ok && sel && outside;
    };
    for (const vm::Layout& l : vm::kLayouts) {
        std::wstring name(l.name, l.name + strlen(l.name));
        check(vm::Theme{}, l, dir + L"menu-" + name + L".png");
    }
    int layout = -1, bad = 0;
    vm::Theme fromFile = vm::readTheme("; a theme\naccent = 0x40C040FF\nlayout = Right\nfont = 2\nnonsense = 1\n", &layout, &bad);
    const bool read = fromFile.accent == 0x40C040FF && layout == 1 && fromFile.font == 2 && bad == 1;
    printf("%s menu: a theme file's accent, layout and font read, a line it doesn't know skipped\n", read ? "pass" : "FAIL");
    ok = ok && read;
    if (read) check(fromFile, vm::kLayouts[layout], dir + L"menu-theme-file.png");
    // Arabic, from lang/ar.txt: DirectWrite joins and orders the letters (menu-ar.png shows it)
    std::string ar;
    if (FILE* f = fopen("lang\\ar.txt", "rb")) {
        char b[4096];
        for (size_t got; (got = fread(b, 1, sizeof(b), f)) > 0;) ar.append(b, got);
        fclose(f);
    }
    vm::Language lang;
    const bool parsed = vm::parseLanguage(ar, lang) && lang.text.count("Player") && lang.text.count("God mode");
    printf("%s menu: lang/ar.txt read (%zu texts; run from the repo's root)\n", parsed ? "pass" : "FAIL", lang.text.size());
    ok = ok && parsed;
    if (parsed) {
        view.title = lang.text["Player"];
        for (auto& r : view.rows) r.label = lang.text["God mode"];
        check(vm::Theme{}, vm::kLayouts[0], dir + L"menu-ar.png");
    }
    return ok ? 0 : 1;
}

int luaHudCheck(ID2D1Factory* d2d, IDWriteFactory* dw, IWICImagingFactory* wic, const std::wstring& out) {
    const int w = 1280, h = 720;
    IWICBitmap* target = nullptr;
    ID2D1RenderTarget* rt = nullptr;
    if (FAILED(wic->CreateBitmap(w, h, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &target)) ||
        FAILED(d2d->CreateWicBitmapRenderTarget(
            target, D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            &rt))) {
        printf("FAIL lua hud: no render target\n");
        return 1;
    }
    OverlayGame game;
    lh::Host host(game);
    const int running = host.loadAll(L"examples\\hud");
    overlayBeginFrame();
    drawRect(0, 0, 1, 1, 0x000000FF);  // stands in for the game
    host.frame();
    const std::vector<Item> list = g_building;
    rt->BeginDraw();
    paint(rt, dw, wic, list, w, h);
    bool ok = SUCCEEDED(rt->EndDraw());
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    ok = ok && SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(out.c_str(), GENERIC_WRITE)) &&
         SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
         SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) && SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) &&
         SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(target, nullptr)) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    if (frame) frame->Release();
    if (enc) enc->Release();
    if (stream) stream->Release();
    std::vector<uint32_t> px(size_t(w) * h);
    WICRect all{0, 0, w, h};
    ok = ok && SUCCEEDED(target->CopyPixels(&all, w * 4, static_cast<UINT>(px.size() * 4), reinterpret_cast<BYTE*>(px.data())));
    auto at = [&](int x, int y) { return px[size_t(y) * w + x]; };  // 0xAARRGGBB
    auto like = [](uint32_t c, uint32_t want, int slack) {
        for (int s = 0; s < 24; s += 8)
            if (std::abs(static_cast<int>((c >> s) & 0xFF) - static_cast<int>((want >> s) & 0xFF)) > slack) return false;
        return true;
    };
    int white = 0;
    for (int y = 587; y < 615; y++)
        for (int x = 90; x < 200; x++) white += (at(x, y) & 0xFFFFFF) == 0xFFFFFF;
    auto expect = [&](bool good, const char* what) {
        printf("%s lua hud: %s\n", good ? "pass" : "FAIL", what);
        ok = ok && good;
    };
    expect(running == 1 && host.mods().size() == 1 && host.mods()[0]->on, "examples/hud loads and runs");
    expect(list.size() == 7, "one frame of it adds 6 drawing calls (a bar of 0 km/h is not drawn)");
    expect(like(at(150, 635), 0x0C0F12, 2), "the panel, 0x101418 at alpha 0xC0 over black");
    expect(like(at(150, 576), 0xFF8000, 8), "the orange line on top of it");
    expect(like(at(150, 625), 0x303840, 2), "the empty speed bar");
    expect(like(at(281, 593), 0x2EE6D6, 8), "the cyan triangle drawn with vh.draw.poly");
    expect((at(40, 607) & 0xFF) > 200 && ((at(40, 607) >> 16) & 0xFF) < 120, "icon.png from the mod's folder, its blue ring");
    expect(white > 40, "\"On foot\" in white with vh.draw.text");
    printf("  wrote %ls (%d white text pixels)\n", out.c_str(), white);
    rt->Release();
    target->Release();
    return ok ? 0 : 1;
}

}  // namespace

bool g_front = true;  // stands in for the game window being in front (this test has no game window)

// drawTextStyled and drawGameText (B28): the picture each makes, read back from its texture.
struct Made { int tex = -1, w = 0, h = 0; const uint32_t* px = nullptr; };
Made lastStyled(const std::function<void()>& draw) {
    overlayBeginFrame();
    draw();
    Made m;
    if (g_building.empty() || g_building.back().kind != IMAGE_) return m;
    m.tex = g_building.back().align;
    std::lock_guard<std::mutex> lock(g_texLock);
    const Texture& t = g_textures[m.tex];
    m.w = t.pw, m.h = t.ph, m.px = t.pixels ? t.pixels->data() : nullptr;
    return m;
}
// Opaque-ish pixels and their mean colour in rows [y0, y1)
struct Ink { int n = 0; float r = 0, g = 0, b = 0; };
Ink inkIn(const Made& m, int y0, int y1, bool (*keep)(uint32_t)) {
    Ink k;
    for (int y = std::max(0, y0); y < std::min(m.h, y1); y++)
        for (int x = 0; x < m.w; x++) {
            const uint32_t p = m.px[y * m.w + x];
            if (!keep(p)) continue;
            const float a = float(p >> 24);
            k.n++, k.r += ((p >> 16) & 255) / a, k.g += ((p >> 8) & 255) / a, k.b += (p & 255) / a;
        }
    if (k.n) k.r /= k.n, k.g /= k.n, k.b /= k.n;
    return k;
}
// The rows that hold any ink, top and bottom
void inkRows(const Made& m, int* top, int* bottom) {
    *top = m.h, *bottom = -1;
    for (int y = 0; y < m.h; y++)
        for (int x = 0; x < m.w; x++)
            if (m.px[y * m.w + x] >> 24) *top = std::min(*top, y), *bottom = std::max(*bottom, y);
}

// layerBegin, layerEnd, layerDraw and drawBlur (B29): what overlayEndFrame publishes
std::vector<Item> published(const std::function<void()>& draw) {
    overlayBeginFrame();
    draw();
    overlayEndFrame();
    std::lock_guard<std::mutex> lock(g_lock);
    return g_published;
}
void panel(float dx, float dy, int rows) {
    drawRect(0.1f + dx, 0.1f + dy, 0.3f, 0.5f, 0x101418E0);
    for (int r = 0; r < rows; r++) {
        char t[32];
        snprintf(t, sizeof t, "Row %d", r);
        drawText(t, 0.12f + dx, (0.12f + r * 0.001f) + dy, 0.02f, 0xFFFFFFFF, 0);  // the offset last, as layerDraw adds it
    }
    const float tri[] = {0.1f + dx, 0.1f + dy, 0.2f + dx, 0.1f + dy, 0.1f + dx, 0.2f + dy};
    drawPoly(tri, 3, 0x3E9AFFFF);
    drawLine(0.1f + dx, 0.65f + dy, 0.4f + dx, 0.65f + dy, 0.002f, 0xFF8020FF);
}
bool layerTests() {
    bool all = true;
    auto check = [&](bool ok, const char* what) {
        printf("%s layers: %s\n", ok ? "pass" : "FAIL", what);
        all = all && ok;
    };
    const int layer = layerBegin(0);
    check(layer >= 1 && layerBegin(0) == -1, "layerBegin(0) makes a layer; a second one on the same thread while recording is refused");
    panel(0, 0, 50);
    overlayBeginFrame();
    std::thread([] { drawRect(0, 0, 1, 1, 0xFF0000FF); }).join();  // another thread draws into the frame, not the layer
    const size_t other = g_building.size();
    layerEnd();
    check(other == 1, "while one thread records, another's draws go into the frame");
    const auto direct = published([] { panel(0.05f, 0.02f, 50); });
    const auto cached = published([&] { layerDraw(layer, 0.05f, 0.02f); });
    check(!direct.empty() && cached == direct, "layerDraw moved 0.05, 0.02 publishes what drawing it there directly does (rects, text, polygon, line)");
    // Whether a frame was published: overlayEndFrame swaps a new list in, so the published list's storage changes. (Not
    // g_dirty: the overlay thread, running by now, clears it after each repaint.)
    auto list = [] {
        std::lock_guard<std::mutex> lock(g_lock);
        return static_cast<const void*>(g_published.data());
    };
    // the same layer and offset again: nothing to publish (the frame is unchanged)
    const void* before = list();
    published([&] { layerDraw(layer, 0.05f, 0.02f); });
    check(list() == before, "the same layer at the same place again: no repaint");
    layerBegin(layer);
    panel(0, 0, 50);
    layerEnd();
    before = list();
    published([&] { layerDraw(layer, 0.05f, 0.02f); });
    check(list() == before, "recording the same calls again changes nothing");
    layerBegin(layer);
    panel(0, 0, 51);
    layerEnd();
    before = list();
    const auto grown = published([&] { layerDraw(layer, 0.05f, 0.02f); });
    check(list() != before && grown.size() == direct.size() + 1, "a layer whose calls changed is painted again, with them");
    // layers in layers, and twice in one frame
    const int outer = layerBegin(0);
    layerDraw(layer, 0.1f, 0);
    drawRect(0, 0, 0.1f, 0.1f, 0x00FF00FF);
    layerEnd();
    const auto nested = published([&] { layerDraw(outer, 0, 0.1f); layerDraw(outer, 0, 0.2f); });
    check(nested.size() == 2 * (grown.size() + 1) && std::abs(nested.back().y - 0.2f) < 1e-6f && std::abs(nested[0].x - 0.2f) < 1e-6f,
          "a layer drawn inside another moves with it; a layer drawn twice is there twice");
    // a mask doesn't move
    const uint8_t grid[4] = {0, 255, 255, 0};
    const int masked = layerBegin(0);
    beginMask(grid, 2, 2);
    drawRect(0, 0, 0.1f, 0.1f, 0xFFFFFFFF);
    endMask();
    layerEnd();
    const auto m = published([&] { layerDraw(masked, 0.3f, 0.3f); });
    check(m.size() == 3 && m[0].kind == MASK_ON_ && m[0].x == 0 && std::abs(m[1].x - 0.3f) < 1e-6f, "a mask's grid stays over the window; what is in it moves");
    layerFree(masked);
    check(published([&] { layerDraw(masked, 0, 0); }).empty() && layerBegin(masked) == -1, "a freed layer draws nothing and can't be recorded");
    check(layerBegin(0) == masked, "its number is given out again");
    layerEnd();
    check(published([&] { layerDraw(999, 0, 0); layerDraw(-1, 0, 0); }).empty(), "a layer never made draws nothing");
    // drawBlur: out of the painted list, into the present hook's; its tint is a rectangle
    std::vector<OverlayBlur> blurs;
    const auto b = published([&] { drawBlur(0.1f, 0.2f, 0.3f, 0.4f, 0.01f, 0x00000080); drawBlur(0, 0, 0, 1, 0.01f, 0); drawBlur(0, 0, 1, 1, 2, 0); });
    overlayBlurRects(&blurs);
    check(b.size() == 1 && b[0].kind == RECT_ && b[0].rgba == 0x00000080 && blurs.size() == 1 && blurs[0].x == 0.1f && blurs[0].h == 0.4f &&
              blurs[0].strength == 0.01f,
          "drawBlur: the blur goes to the frame's list, its tint is painted; no width or a strength past 1 is refused");
    const int bl = layerBegin(0);
    drawBlur(0.1f, 0.1f, 0.2f, 0.2f, 0.02f, 0);
    layerEnd();
    published([&] { layerDraw(bl, 0.5f, 0); });
    overlayBlurRects(&blurs);
    check(blurs.size() == 1 && std::abs(blurs[0].x - 0.6f) < 1e-6f, "a blur in a layer moves with it");
    published([] { drawRect(0, 0, 0.1f, 0.1f, 0xFFFFFFFF); });
    overlayBlurRects(&blurs);
    check(blurs.empty(), "a frame with no blur has none");
    // the plugin's cost: 2000 text rows drawn each frame against one layerDraw (the publish is ViceHook's, after it)
    const int big = layerBegin(0);
    panel(0, 0, 2000);
    layerEnd();
    LARGE_INTEGER f, t0, t1, t2;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < 20; i++) overlayBeginFrame(), panel(0, 0, 2000);
    QueryPerformanceCounter(&t1);
    for (int i = 0; i < 20; i++) overlayBeginFrame(), layerDraw(big, 0, 0);
    QueryPerformanceCounter(&t2);
    const double directMs = 1000.0 * (t1.QuadPart - t0.QuadPart) / f.QuadPart / 20, layerMs = 1000.0 * (t2.QuadPart - t1.QuadPart) / f.QuadPart / 20;
    printf("      a frame of 2000 rows: %.3f ms drawn, %.4f ms as a layer\n", directMs, layerMs);
    check(layerMs * 20 < directMs, "a cached layer costs the plugin a twentieth of drawing it, or less");
    overlayBeginFrame();
    overlayEndFrame();
    return all;
}

bool styledTextTests() {
    overlaySizeForTest(1280, 720);
    bool all = true;
    auto check = [&](bool ok, const char* what) {
        printf("%s styled text: %s\n", ok ? "pass" : "FAIL", what);
        all = all && ok;
    };
    VhTextStyle st{sizeof(VhTextStyle)};
    st.textSize = 0.08f, st.rgba = 0xFFFFFFFF, st.rgbaBottom = 0xFF0000FF;
    st.outline = 0.005f, st.outlineRgba = 0x000000FF;
    const int grad = textStyleCreate(&st);
    check(grad >= 0 && textStyleCreate(&st) == grad, "the same values give the same style");
    VhTextStyle tiny{8};
    check(textStyleCreate(nullptr) == -1 && textStyleCreate(&tiny) >= 0 && textStyleCreate(&tiny) != grad,
          "a null style is refused, a short one reads as zeros");

    const Made g = lastStyled([&] { drawTextStyled("HHHH", 0.1f, 0.1f, 0, 0, grad); });
    check(g.px && g.w > 0, "drawTextStyled makes a picture and draws it");
    if (!g.px) return false;
    int top, bottom;
    inkRows(g, &top, &bottom);
    // fill: bright pixels (not the black outline); the top third whiter, the bottom third redder
    auto fill = [](uint32_t p) { return (p >> 24) > 250 && ((p >> 16) & 255) > 128; };
    const int third = (bottom - top) / 3;
    const Ink up = inkIn(g, top, top + third, fill), down = inkIn(g, bottom - third, bottom + 1, fill);
    check(up.n && down.n && up.g > down.g + 0.3f && down.r > 0.9f, "a gradient from white at the top to red at the bottom");
    auto dark = [](uint32_t p) { return (p >> 24) > 250 && ((p >> 16) & 255) < 30 && ((p >> 8) & 255) < 30; };
    check(inkIn(g, 0, g.h, dark).n > 100, "a black outline around it");
    check(lastStyled([&] { drawTextStyled("HHHH", 0.1f, 0.1f, 0, 0, grad); }).tex == g.tex, "drawn again: the same picture, kept");

    // a shadow 0.01 of 720 (7 px) down and right: ink below the text's own
    VhTextStyle sh = st;
    sh.outline = 0, sh.rgbaBottom = 0, sh.shadowX = sh.shadowY = 0.01f, sh.shadowRgba = 0x00FF00FF;
    const Made s = lastStyled([&] { drawTextStyled("HHHH", 0.1f, 0.1f, 0, 0, textStyleCreate(&sh)); });
    int sTop, sBottom;
    inkRows(s, &sTop, &sBottom);
    auto green = [](uint32_t p) { return (p >> 24) > 250 && ((p >> 8) & 255) > 250 && ((p >> 16) & 255) < 5; };
    check(s.px && inkIn(s, sBottom - 5, sBottom + 1, green).n > 10, "a green shadow below and to the right");

    // wrapping: four words in a box narrower than two of them make more lines; shrinking fits them in the box
    VhTextStyle wr{sizeof(VhTextStyle)};
    wr.textSize = 0.05f, wr.rgba = 0xFFFFFFFF;
    const char* words = "one two three four";
    const Made line = lastStyled([&] { drawTextStyled(words, 0.1f, 0.1f, 0, 0, textStyleCreate(&wr)); });
    wr.fit = VH_TEXT_WRAP;
    const Made wrapped = lastStyled([&] { drawTextStyled(words, 0.1f, 0.1f, 0.1f, 0, textStyleCreate(&wr)); });
    check(line.px && wrapped.px && wrapped.h > line.h * 2 && wrapped.w < line.w, "wrapped in a box 128 px wide: 3 lines or more");
    wr.fit = VH_TEXT_SHRINK;
    const Made shrunk = lastStyled([&] { drawTextStyled(words, 0.1f, 0.1f, 0.1f, 0.05f, textStyleCreate(&wr)); });
    int kTop, kBottom;
    if (shrunk.px) inkRows(shrunk, &kTop, &kBottom);
    check(shrunk.px && kBottom - kTop <= 36 + 2, "shrunk to fit a box 128 x 36 px");

    // tracking widens; kerning off widens AVAVAV (Segoe UI kerns AV)
    wr.fit = VH_TEXT_ONE_LINE;
    const Made plain = lastStyled([&] { drawTextStyled("AVAVAV", 0.1f, 0.1f, 0, 0, textStyleCreate(&wr)); });
    wr.tracking = 0.2f;
    const Made tracked = lastStyled([&] { drawTextStyled("AVAVAV", 0.1f, 0.1f, 0, 0, textStyleCreate(&wr)); });
    wr.tracking = 0, wr.noKerning = 1;
    const Made unkerned = lastStyled([&] { drawTextStyled("AVAVAV", 0.1f, 0.1f, 0, 0, textStyleCreate(&wr)); });
    check(plain.px && tracked.w >= plain.w + 30 && unkerned.w > plain.w, "tracking spreads the letters, no kerning widens AVAVAV");
    printf("      widths: plain %d, tracked %d, unkerned %d\n", plain.w, tracked.w, unkerned.w);

    // centred on its point with no box; right-aligned ends there
    wr.noKerning = 0, wr.align = 1;
    overlayBeginFrame();
    drawTextStyled("Centre", 0.5f, 0.5f, 0, 0, textStyleCreate(&wr));
    const Item centred = g_building.empty() ? Item{} : g_building.back();
    check(!g_building.empty() && std::abs((centred.x + centred.w / 2) - 0.5f) < 0.01f, "centred on x with no box");

    // the software path's text (GDI)
    g_softText = true;
    const Made soft = lastStyled([&] { drawTextStyled("Soft HHHH", 0.1f, 0.1f, 0, 0, grad); });
    g_softText = false;
    check(soft.px && soft.tex != g.tex && inkIn(soft, 0, soft.h, dark).n > 50, "the software path draws it too, outlined");

    // the game's font: "box" squares, 5 glyphs in two words; wrapped in a box 3 glyphs wide, the second word moves down
    VhTextStyle gs{sizeof(VhTextStyle)};
    gs.textSize = 32.f / 720, gs.rgba = 0xFFFFFFFF;
    const int gstyle = textStyleCreate(&gs);
    const Made one = lastStyled([&] { drawGameText("box", "AB CDE", 0.1f, 0.1f, 0, 0, gstyle); });
    gs.fit = VH_TEXT_WRAP;
    const Made two = lastStyled([&] { drawGameText("box", "AB CDE", 0.1f, 0.1f, 64.f / 1280, 0, textStyleCreate(&gs)); });
    int oTop, oBottom, tTop, tBottom;
    if (one.px) inkRows(one, &oTop, &oBottom);
    if (two.px) inkRows(two, &tTop, &tBottom);
    // each square is 16 px on a 20 px pen step; a row across the first line's middle crosses 5 squares
    int runs = 0;
    if (one.px)
        for (int x = 1, y = (oTop + oBottom) / 2; x < one.w; x++)
            runs += (one.px[y * one.w + x] >> 24) > 128 && (one.px[y * one.w + x - 1] >> 24) <= 128;
    check(one.px && runs == 5 && oBottom - oTop >= 14 && oBottom - oTop <= 18, "game text: 5 squares 16 px high on one line");
    check(two.px && tBottom - tTop > 2 * 16, "game text wrapped: the second word on a line of its own");
    lastStyled([&] { drawGameText("nofont", "AB", 0.1f, 0.1f, 0, 0, gstyle); });
    check(g_building.empty(), "a font with no atlas draws nothing");

    // styleDilate: one pixel grown by 2 covers what is 2 px from it, part of what is 2.2 px, and nothing 3 px away
    std::vector<uint8_t> dot(11 * 11, 0);
    dot[5 * 11 + 5] = 255;
    const std::vector<uint8_t> grown = styleDilate(dot, 11, 11, 2);
    check(grown[5 * 11 + 7] == 255 && grown[5 * 11 + 8] == 0 && grown[6 * 11 + 7] > 0 && grown[6 * 11 + 7] < 255,
          "the outline grows the text by its width, antialiased at the edge");
    overlaySizeForTest(0, 0);
    return all;
}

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
    // The drawing calls of 0.11.0, and preloading and releasing textures.
    const bool kindsOk = newKindsCheck(d2d, dw, wic) == 0;
    const bool texturesOk = texturesCheck(d2d, dw, wic, argv[1]) == 0;
    ok = ok && kindsOk && texturesOk;
    // Fonts from files and by name, and animated GIFs (after 0.14.2).
    ok = fontsAndFramesCheck(d2d, dw, wic) == 0 && ok;
    // Lua drawing, through this overlay, to lua-hud.png beside the output.
    std::wstring hudPng = argv[2];
    const size_t slash = hudPng.find_last_of(L"\\/");
    hudPng = (slash == std::wstring::npos ? L"" : hudPng.substr(0, slash + 1)) + L"lua-hud.png";
    ok = luaHudCheck(d2d, dw, wic, hudPng) == 0 && ok;
    ok = menuLayoutsCheck(d2d, dw, wic, slash == std::wstring::npos ? L"" : hudPng.substr(0, slash + 1)) == 0 && ok;

    // Drawing from several threads at once (a plugin's own thread beside the script thread): every item arrives.
    std::vector<Item> many = listOf([] {
        std::vector<std::thread> ts;
        for (int t = 0; t < 4; t++)
            ts.emplace_back([] {
                for (int i = 0; i < 2000; i++) drawRect(0.1f, 0.1f, 0.1f, 0.1f, 0xFFFFFFFFu);
            });
        for (std::thread& t : ts) t.join();
    });
    const bool threads = many.size() == 8000;
    printf("%s drawRect from four threads at once: %zu of 8000 items\n", threads ? "pass" : "FAIL", many.size());
    ok = ok && threads;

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
    ok = styledTextTests() && ok;
    ok = layerTests() && ok;
    printf("%s: %zu items, texture %d\n", ok ? "PASS" : "FAIL", items, tex);
    return ok ? 0 : 1;
}
