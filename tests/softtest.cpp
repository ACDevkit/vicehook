// Renders a sample draw list through the overlay's painter without Direct2D (paintSoft) into a BMP, laid over a
// checkered stand-in for the game:
//   softtest.exe <image file> <out.bmp>
#include "../src/overlay.cpp"

#include <cstdarg>

void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

const std::wstring& vhDir() {
    static std::wstring d = L".";
    return d;
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fprintf(stderr, "usage: softtest <image> <out.bmp>\n"); return 2; }
    const int w = 1280, h = 720;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        printf("no Windows Imaging Component: images are off\n");
    char path[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, argv[1], -1, path, sizeof(path), nullptr, nullptr);
    overlayBeginFrame();
    int tex = createTexture(path);
    drawRect(0.02f, 0.03f, 0.30f, 0.60f, 0x0E1118E0);     // a menu's panel
    drawRect(0.02f, 0.03f, 0.30f, 0.07f, 0xFF3E9AFF);     // its header, opaque
    drawImage(tex, 0.02f, 0.03f, 0.30f, 0, 1.f);          // aspect kept
    drawImage(tex, 0.55f, 0.55f, 0.20f, 0.15f, 0.5f);     // stretched, half opacity
    drawImage(createTexture("no-such-file.png"), 0, 0, 1, 1, 1.f);  // -1: draws nothing
    for (int i = 0; i < 8; i++) {
        if (i == 2) drawRect(0.02f, 0.20f + i * 0.045f, 0.30f, 0.045f, 0xFFFFFF30);  // the selected row
        char row[64];
        snprintf(row, sizeof row, "Menu row %d", i + 1);
        drawText(row, 0.03f, 0.21f + i * 0.045f, 0.026f, 0xF2F2F7FF, 0);
        drawText(i % 2 ? "On" : "12:00", 0.31f, 0.21f + i * 0.045f, 0.026f, 0x2EE6D6FF, 2);
    }
    drawText("centre, large", 0.5f, 0.05f, 0.06f, 0xFFFFFFFF, 1);
    drawText("half clear red, small", 0.5f, 0.14f, 0.02f, 0xFF202080, 1);
    drawText("\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87 \xC3\xA9\xC3\xA0\xC3\xBC", 0.5f, 0.18f, 0.03f, 0xFFFFFFFF, 1);
    showNotification("First notification");
    showNotification("Plugins reloaded: 1 unloaded, 1 loaded");
    overlayToasts();

    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    Soft s;
    s.px = px.data();
    s.w = w;
    s.h = h;
    paintSoft(s, wic, g_building);
    // Over a checkered background, as the layered window would show it over the game.
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint32_t bg = ((x / 40 + y / 40) & 1) ? 0x6080A0 : 0x405070, c = px[static_cast<size_t>(y) * w + x], k = 255 - (c >> 24);
            const uint32_t b = (bg & 0xFF) * k / 255 + (c & 0xFF), g = ((bg >> 8) & 0xFF) * k / 255 + ((c >> 8) & 0xFF),
                           r = ((bg >> 16) & 0xFF) * k / 255 + ((c >> 16) & 0xFF);
            px[static_cast<size_t>(y) * w + x] = std::min<uint32_t>(b, 255) | std::min<uint32_t>(g, 255) << 8 | std::min<uint32_t>(r, 255) << 16 | 0xFF000000u;
        }
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + static_cast<DWORD>(px.size() * 4);
    FILE* f = _wfopen(argv[2], L"wb");
    if (!f) { fprintf(stderr, "cannot write the picture\n"); return 1; }
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&ih, sizeof ih, 1, f);
    fwrite(px.data(), 4, px.size(), f);
    fclose(f);
    printf("painted %zu items\n", g_building.size());
    return 0;
}
