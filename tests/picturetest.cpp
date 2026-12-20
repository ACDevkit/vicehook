// Offline test, no running game required. Pass a game folder to check the
// real UI store and both rendering paths. No images are written.
#include "../src/overlay.cpp"
#include "../menu/preview.h"
#include "../menu/spawnlist.h"
#include "../menu/weaponlist.h"
#include <cstdarg>

void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}
std::atomic<bool> g_perfLog{false};
double perfMs() { return double(GetTickCount64()); }
bool frameInFrameNow() { return false; }  // present.cpp's, which this test doesn't build: the overlay keeps its window
void framePicture(const uint32_t*, int, int, RECT, int, int) {}
void phonePictureSet(const uint32_t*, int, int) {}  // present.cpp's (B14)
const std::wstring& vhDir() {
    static const std::wstring dir = L".";
    return dir;
}
// gameatlas.cpp's, which this test doesn't build (drawGameText's atlas): never ready
VH_API int gameAtlas(int*, int*, int*, float*) { return -1; }
VH_API BOOL gameAtlasFont(int, char*, int, float*, float*) { return FALSE; }
VH_API int gameAtlasSdf(const char*, int*, int*, int*, float*, float*) { return -1; }
VH_API BOOL gameAtlasSdfGlyph(const char*, const char*, uint32_t, VhAtlasPlace*) { return FALSE; }

#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (false)

int wmain(int argc, wchar_t** argv) {
    using vm::Preview;
    gamepic::Request r;
    CHECK(!gamepic::parse("game-preview:i/", r));
    CHECK(!gamepic::parse("game-preview:q/0000000000000001", r));
    CHECK(!gamepic::parse("game-preview:v/0000000000000000", r));
    CHECK(!gamepic::parse("game-preview:i/0123456789abcdef.png", r));
    CHECK(gamepic::parse("game-preview:i/0123456789abcdef", r) && r.icon && r.key == 0x0123456789abcdefull);
    // game-picture: a UI texture as it is, by its name (name64 of it) or by its key
    CHECK(gamepic::parse("game-picture:GRID_SML_L_VEH_FLAMINGO", r) && r.raw && !r.icon && r.key == ttpf::name64("grid_sml_l_veh_flamingo"));
    CHECK(gamepic::parse("game-picture:#0123456789ABCDEF", r) && r.raw && r.key == 0x0123456789abcdefull);
    CHECK(!gamepic::parse("game-picture:", r) && !gamepic::parse("game-picture:#0123", r) && !gamepic::parse("game-picture:a b", r));
    CHECK(!gamepic::parse("game-picture:#0000000000000000", r) && !gamepic::parse("game-picture:#01234567890abcdeg", r));
    CHECK(gamepic::isRequest("game-picture:x") && gamepic::isRequest("game-preview:v/1") && !gamepic::isRequest("pictures/a.png"));
    const Preview flamingo{Preview::Vehicle, ttpf::name64("inflatableflamingo"), "inflatableflamingo"};
    const Preview missing{Preview::Vehicle, ttpf::name64("wheelchair"), "wheelchair"};
    CHECK(vm::native::picture(flamingo) == ttpf::name64("GRID_SML_L_VEH_FLAMINGO"));
    CHECK(!vm::native::picture(missing) && !vm::native::picture({}));
    // A pending request must be retried. Zero is a valid texture ID.
    vm::native::Requests pending;
    CHECK(pending.get(flamingo, [](const char*) { return -2; }) == -2);
    CHECK(pending.get(flamingo, [](const char*) { return 0; }) == 0);
    vm::native::Requests legacy;
    int calls = 0;
    auto miss = [&](const auto&) { ++calls; return -1; };
    CHECK(legacy.get(missing, miss) == -1 && !calls);
    CHECK(legacy.get(flamingo, miss) == -1 && legacy.get(flamingo, miss) == -1 && calls == 1);
    std::vector<Preview> rows;
    auto shelf = [&](const SpawnShelf& group, Preview::Kind kind) {
        for (int g = 0; g < group.count; ++g)
            for (int i = 0; i < group.groups[g].count; ++i) {
                const auto& model = group.groups[g].models[i];
                rows.push_back({kind, model.key, model.name});
            }
    };
    shelf(kVehicles, Preview::Vehicle);
    shelf(kPeds, Preview::None);
    for (const auto& group : kProps) shelf(group, Preview::Prop);
    for (const auto& group : kWeapons)
        for (int i = 0; i < group.count; ++i) rows.push_back({Preview::Weapon, group.weapons[i].key});

    // The same catalog ID that selects the rim also selects its picture.
    std::set<uint64_t> rimPictures;
    for (const auto& slot : kLooks) {
        if (slot.slot != vm::native::rimSlot) continue;
        for (int i = 0; i < slot.count; ++i) {
            const Preview rim{Preview::Rim, slot.ids[i]};
            const auto key = vm::native::picture(rim);
            CHECK(key && rimPictures.insert(key).second);
            rows.push_back(rim);
        }
    }
    CHECK(!rimPictures.empty() && rimPictures.size() == std::size(vm::native::rims));
    CHECK(!vm::native::picture({Preview::Rim, 0}));
    vm::PreviewCache files;
    CHECK(files.texture(rows.back(), miss) == -1 && calls == 1);

    CHECK(createTexture("game-preview:v/bad") == -1);
    // the game's folder on a layer's command line (larp run "<game>\\game_scarlett_master.exe")
    const auto args = gamepic::argsAfterProgram(L"\"C:\\x\\larp.exe\" run \"D:\\My Games\\GTA6\\game_scarlett_master.exe\" --console series-x");
    CHECK(args.size() == 4 && args[0] == L"run" && args[1] == L"D:\\My Games\\GTA6\\game_scarlett_master.exe" && args[3] == L"series-x");
    CHECK(createTexture("game-picture:") == -1);
    const bool live = argc > 1;
    vm::native::Requests requests;
    auto request = [&](const Preview& row) { return requests.get(row, [](const char* file) { return createTexture(file); }); };
    if (live) {
        if (!wcscmp(argv[1], L"--vodka")) {
            const auto dir = gamepic::vodkaFolder();
            CHECK(!dir.empty() && !gamepic::under(dir).empty());
            SetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", dir.c_str());
        } else if (wcscmp(argv[1], L"--auto")) {
            SetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", argv[1]);
        }
        CHECK(request(flamingo) == -2);
        CHECK(request(flamingo) == -2);
        openGamePictures();
        if (!wcscmp(argv[1], L"--missing")) {
            CHECK(request(flamingo) == -1);
            printf("PASS missing store\n");
            return 0;
        }
        CHECK(ttpf::isOpen() && request(flamingo) == 0);
        CHECK(createTexture("game-preview:v/823335ecd7724117") == -1);
        // game-picture: the same vehicle picture as it is, and a 512x1024 portrait picture by its key, alpha premultiplied
        const int asIs = createTexture("game-picture:GRID_SML_L_VEH_FLAMINGO");
        CHECK(asIs >= 0 && asIs != request(flamingo) && createTexture("game-picture:GRID_SML_L_VEH_FLAMINGO") == asIs);
        CHECK(createTexture("game-picture:NO_SUCH_UI_PICTURE_AT_ALL") == -1);
        const int tall = createTexture("game-picture:#0132d0f02d2ee1ee");
        int iw = 0, ih = 0, frames = 0, ms = -1;
        CHECK(tall >= 0 && getImageInfo(tall, &iw, &ih, &frames, &ms) && iw == 512 && ih == 1024 && frames == 1 && ms == 0);
        ttpf::Picture pic;
        std::string why;
        gamepic::Request portrait;
        CHECK(gamepic::parse("game-picture:#0132d0f02d2ee1ee", portrait) && gamepic::decode(portrait, pic, why));
        CHECK(pic.width == 512 && pic.height == 1024 && pic.bgra.size() == 512u * 1024u);
        bool premultiplied = true;
        for (uint32_t c : pic.bgra)
            premultiplied = premultiplied && (c & 255) <= (c >> 24) && (c >> 8 & 255) <= (c >> 24) && (c >> 16 & 255) <= (c >> 24);
        CHECK(premultiplied);
    }
    if (!live) {
        // No worker or game files in CI. Check both the first and pending calls.
        CHECK(request(flamingo) == -2 && request(flamingo) == -2);
        CHECK(!ttpf::isOpen());
    }
    int matches[Preview::Rim + 1] = {};
    Soft sw;
    if (live) {
        // Exercise the 0.11 preload worker, software, release and additive paths
        // on the same native texture. No WIC file exists for this request.
        const int id = request(flamingo);
        preloadTextures(&id, 1);
        for (ULONGLONG end = GetTickCount64() + 5000; GetTickCount64() < end; Sleep(5)) {
            std::lock_guard<std::mutex> lock(g_texLock);
            if (!g_textures[id].loading) break;
        }
        overlayPreloadStop();
        const auto preloaded = g_textures[id].cpu;
        CHECK(preloaded && !preloaded->empty() && !g_textures[id].failed);
        const auto* img = softImage(sw, nullptr, id);
        CHECK(img && img->px == *preloaded && !g_textures[id].cpu);
        releaseTexture(id);
        tendTextures(&sw);
        CHECK(!sw.images.count(id) && request(flamingo) == id);
        int w = 0, h = 0;
        const auto additive = texturePixels(nullptr, id, &w, &h);
        CHECK(additive && w == 512 && h == 256 && *additive == *preloaded);
        releaseTexture(id);
        tendTextures(&sw);
        CHECK(!g_textures[id].cpu && !g_textures[id].drop);
    }
    for (auto& row : rows) {
        // a ped kit with no known name is listed by its key, as 16 hex digits (tools/spawnlist.py)
        const bool byKey = row.model && strlen(row.model) == 16 && strspn(row.model, "0123456789abcdef") == 16;
        if (row.model) CHECK(byKey ? std::strtoull(row.model, nullptr, 16) == row.key : ttpf::name64(row.model) == row.key);
        const uint64_t key = vm::native::picture(row);
        if (!key) {
            CHECK(request(row) == -1);
            continue;
        }
        ++matches[row.kind];
        if (!live) continue;
        CHECK(ttpf::has(key));
        const int id = request(row);
        CHECK(id >= 0 && request(row) == id && g_textures[id].game.key == key);
        ++g_texFrame;
        auto* img = softImage(sw, nullptr, id);
        CHECK(img && img->w == 512 && img->h == 256 && img->px.size() == 512u*256u);
        CHECK(std::all_of(img->px.begin(), img->px.end(), [](uint32_t c) { return (c >> 24) == 255; }));
        CHECK(std::any_of(img->px.begin(), img->px.end(), [&](uint32_t c) { return c != img->px.front(); }));
        CHECK(sw.images.size() <= kDecodedMax);
    }
    CHECK(matches[0] == 0 && matches[1] == std::size(vm::native::vehicles) &&
          matches[2] == std::size(vm::native::props) && matches[3] == std::size(vm::native::inventory) &&
          matches[Preview::Rim] == std::size(vm::native::rims));
    if (live) {
        CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
        ID2D1Factory* factory = nullptr;
        CHECK(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)));
        ID2D1DCRenderTarget* rt = nullptr;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        CHECK(SUCCEEDED(factory->CreateDCRenderTarget(&props, &rt)));
        for (int i = 0; i < int(g_textures.size()); ++i) {
            if (g_textures[i].game.raw) continue;  // game-picture: its own size
            ++g_texFrame;
            ID2D1Bitmap* bmp = texture(rt, nullptr, i);
            CHECK(bmp && bmp->GetPixelSize().width == 512 && bmp->GetPixelSize().height == 256);
        }
        CHECK(std::count_if(g_textures.begin(), g_textures.end(), [](const auto& t){return t.bitmap;}) <= int(kDecodedMax));
        CHECK(texture(rt, nullptr, request(flamingo)));
        for (auto& t : g_textures) if (t.bitmap) t.bitmap->Release();
        rt->Release();
        factory->Release();
        CoUninitialize();
    }
    printf("PASS vehicles %d, props %d, inventory %d, rims %d, registered textures %zu\n",
           matches[1], matches[2], matches[3], matches[Preview::Rim], g_textures.size());
    return 0;
}
