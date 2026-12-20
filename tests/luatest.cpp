// Lua mods without the game: menu/luahost.cpp with a stand-in game. Writes test mods into a temp folder, then checks
// load, the menu items, hotkeys, frames, files, reload, a failing mod turned off alone (file and line in the log), and
// the sandbox. build/Release/luatest.exe; prints PASS or FAIL.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../menu/luahost.h"
#include "../lua/runner.h"

namespace {

int g_fail, g_pass;
void check(const char* what, bool ok, const std::string& detail = "") {
    printf("%s %s%s%s\n", ok ? "pass" : "FAIL", what, ok || detail.empty() ? "" : ": ", ok ? "" : detail.c_str());
    (ok ? g_pass : g_fail)++;
}

struct FakeGame : lh::Game {
    std::vector<std::string> notes, logs;
    std::vector<std::pair<uint64_t, std::vector<uint64_t>>> calls;
    std::map<uint64_t, std::vector<uint64_t>> results;  // native id -> result cells
    std::vector<uint64_t> spawned;
    uint64_t now = 1000;
    bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) override {
        if (id == 0x1111111111111111ull) return *why = "not in this game", false;
        if (id == 0xF111EDull && n >= 1 && cells[n - 1]) memcpy(reinterpret_cast<void*>(cells[n - 1]), "\x2A\0\0\0", 4);  // fills its pointer argument with 42
        calls.push_back({id, std::vector<uint64_t>(cells, cells + n)});
        auto r = results.find(id);
        for (int i = 0; i < 4; i++) ret[i] = r != results.end() && i < static_cast<int>(r->second.size()) ? r->second[i] : 0;
        return true;
    }
    void notify(const std::string& t) override { notes.push_back(t); }
    void log(const std::string& t) override { logs.push_back(t); }
    bool spawn(lh::ModelKind, uint64_t model, Vector3, float, Entity* out) override {
        if (model != 0xABCDEF0123ull) return false;
        spawned.push_back(model);
        out->a = 7, out->b = 9;
        return true;
    }
    bool modelInfo(uint64_t key, std::string* name, lh::ModelKind* kind) override {
        if (key != 0xABCDEF0123ull) return false;
        *name = "Test car", *kind = lh::VEHICLE;
        return true;
    }
    bool findModel(const std::string& name, uint64_t* key, lh::ModelKind* kind) override {
        if (name != "Test car") return false;
        *key = 0xABCDEF0123ull, *kind = lh::VEHICLE;
        return true;
    }
    std::vector<uint32_t> parts(Entity, bool* full) override { return *full = true, std::vector<uint32_t>{11, 22}; }
    bool addPart(Entity, uint32_t id) override { return id == 33; }
    bool removePart(Entity, uint32_t id) override { return id == 11; }
    int changes = 0, backs = 0;
    bool changeModel(uint64_t key) override { return key == 0xBEEF && ++changes; }
    bool backToOwn() override { return ++backs; }
    uint64_t session() override { return 0x1234567890ull; }
    uint64_t ticks() override { return now; }
    uint32_t version() override { return 0x000900; }
    std::vector<std::string> draws;  // vh.draw calls, as text
    void put(const char* fmt, ...) {
        char b[512];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(b, sizeof(b), fmt, ap);
        va_end(ap);
        draws.push_back(b);
    }
    void drawRect(float x, float y, float w, float h, uint32_t c) override { put("rect %.2f %.2f %.2f %.2f %08X", x, y, w, h, c); }
    void drawLine(float x1, float y1, float x2, float y2, float wd, uint32_t c) override {
        put("line %.2f %.2f %.2f %.2f %.3f %08X", x1, y1, x2, y2, wd, c);
    }
    void drawPoly(const float* xy, int n, uint32_t c) override { put("poly %d %.2f %.2f %08X", n, xy[0], xy[2 * n - 1], c); }
    void drawText(const std::string& s, float x, float y, float size, uint32_t c, int align, int font) override {
        put("text %s %.2f %.2f %.2f %08X %d %d", s.c_str(), x, y, size, c, align, font);
    }
    void drawImage(int id, float x, float y, float w, float h, float o) override { put("image %d %.2f %.2f %.2f %.2f %.2f", id, x, y, w, h, o); }
    float textWidth(const std::string& s, float size) override { return static_cast<float>(s.size()) * size; }
    int texture(const std::wstring& path) override { return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES ? -1 : 3; }
    // the game's UI store: one picture by name, one by key, one name pending while the store opens
    int gameTexture(const std::string& name) override {
        return name == "game-picture:GRID_SML_L_VEH_FLAMINGO" ? 7 : name == "game-picture:#0132d0f02d2ee1ee" ? 8
               : name == "game-picture:SLOW" ? -2 : -1;
    }
    bool hasPad = false;
    VhPad padState{};
    bool pad(VhPad* out) override { return hasPad && (*out = padState, true); }
    bool mouse(float* x, float* y, bool* inside, int* buttons) override {
        return *x = 0.25f, *y = 1.5f, *inside = false, *buttons = 5, true;
    }
    std::vector<std::pair<uint32_t, int>> blocks;
    void block(uint32_t what, int vk) override { blocks.push_back({what, vk}); }
    std::vector<std::string> emitted;  // with bus: what went onto it
    bool bus = false;
    int emit(const std::string& name, const std::string& json) override {
        if (!bus) return -1;
        emitted.push_back(name + " " + json);
        return 1;
    }
    bool drew(const std::string& s) const {
        for (auto& d : draws)
            if (d == s) return true;
        return false;
    }

    bool noted(const std::string& s, bool prefix = false) const {
        for (auto& n : notes)
            if (prefix ? n.rfind(s, 0) == 0 : n.find(s) != std::string::npos) return true;
        return false;
    }
    bool logged(const std::string& s) const {
        for (auto& n : logs)
            if (n.find(s) != std::string::npos) return true;
        return false;
    }
};

std::wstring g_root;
void put(const std::wstring& rel, const std::string& text) {
    std::wstring path = g_root + L"\\" + rel;
    CreateDirectoryW(path.substr(0, path.rfind(L'\\')).c_str(), nullptr);
    FILE* f = _wfopen(path.c_str(), L"wb");
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}
bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

lh::Mod* find(lh::Host& h, const char* folder) {
    for (auto& m : h.mods())
        if (m->folder == folder) return m.get();
    return nullptr;
}

size_t index(lh::Host& h, const char* folder) {
    for (size_t i = 0; i < h.mods().size(); i++)
        if (h.mods()[i]->folder == folder) return i;
    return SIZE_MAX;
}

const char* kAlpha = R"(
local page = vh.page("Alpha")
local runs, frames = 0, 0
page:action("Run", function() runs = runs + 1 vh.notify("ran " .. runs) end)
page:toggle("Flag", false, function(on) vh.notify("flag " .. tostring(on)) end)
page:choice("Pick", {"one", "two", "three"}, 2, function(i) vh.notify("picked " .. i) end)
local sub = vh.page("Alpha more")
page:link("More", sub)
sub:info("hello")
vh.hotkey("F7", function() vh.notify("F7 pressed") end)
vh.on_frame(function() frames = frames + 1 end)
page:action("Frames", function() vh.notify("frames " .. frames) end)
page:action("Save", function() vh.write_file("data.txt", "count=" .. runs) end)
page:action("Load", function() vh.notify("file " .. tostring(vh.read_file("data.txt"))) end)
page:action("Natives", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  vh.native("ENTITY::SET_ENTITY_HEADING", me, 1.5)
  vh.notify(string.format("at %.1f %.1f %.1f %s", at.x, at.y, at.z, tostring(me ~= nil)))
end)
page:action("Spawn", function()
  local key = vh.find_model("Test car")
  local car = vh.spawn_vehicle(key, {x = 1, y = 2, z = 3}, 0.5)
  local name, kind = vh.model_name(key)
  local parts, full = vh.vehicle_parts(car)
  vh.notify(string.format("spawned %s %s %d parts %s %s", name, kind, #parts, tostring(vh.add_part(car, 33)),
    tostring(vh.spawn_vehicle(5, {x = 0, y = 0, z = 0}))))
  vh.notify(string.format("full %s removed %s %s session %X", tostring(full), tostring(vh.remove_part(car, 11)),
    tostring(vh.remove_part(car, 12)), vh.session()))
  vh.notify(string.format("model %s %s back %s", tostring(vh.change_model(0xBEEF)), tostring(vh.change_model(5)),
    tostring(vh.back_to_own())))
end)
page:action("Ask", function() vh.ask_text("Name it", "start", function(t) vh.notify("named " .. t) end) end)
page:action("Open", function() sub:open() vh.back() end)
vh.notify("alpha " .. vh.mod.name .. " " .. vh.mod.version .. " on " .. vh.version())
)";

}  // namespace

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line before it
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_root = std::wstring(tmp) + L"vh-luatest-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_root.c_str(), nullptr);
    std::wstring scripts = g_root + L"\\scripts";
    CreateDirectoryW(scripts.c_str(), nullptr);

    put(L"scripts\\alpha\\manifest.ini", "# test\nname = Alpha Mod\nversion = 1.2.3\nauthor = Tester\nmin_vicehook = 0.9.0\n");
    put(L"scripts\\alpha\\main.lua", kAlpha);
    // Fails on its third frame.
    put(L"scripts\\gamma\\main.lua", "local n = 0\nvh.page('Gamma'):info('x')\nvh.on_frame(function()\n  n = n + 1\n  if n == 3 then error('boom') end\nend)\n");
    put(L"scripts\\delta\\main.lua", "local x = 1\nlocal = 2\n");                       // syntax error, line 2
    put(L"scripts\\epsilon\\main.lua", "local t = nil\n\nprint(t.field)\n");             // runtime error at load, line 3
    put(L"scripts\\newer\\manifest.ini", "name = Newer\nmin_vicehook = 9.0.0\n");
    put(L"scripts\\newer\\main.lua", "vh.notify('newer ran')\n");
    put(L"scripts\\noscript\\readme.txt", "not a mod\n");
    std::string marker = "C:\\Windows\\Temp\\vh-luatest-os-execute.txt";
    DeleteFileA(marker.c_str());
    put(L"scripts\\sandbox\\main.lua", R"(
local r = {}
local function try(name, f) local ok, e = pcall(f) r[#r + 1] = name .. "=" .. (ok and "allowed" or "blocked") end
try("os.execute", function() os.execute("echo x > C:\\Windows\\Temp\\vh-luatest-os-execute.txt") end)
try("io.open", function() io.open("C:\\Windows\\win.ini") end)
try("io.popen", function() io.popen("dir") end)
try("package.loadlib", function() package.loadlib("kernel32.dll", "*") end)
try("require", function() require("os") end)
try("debug", function() debug.getinfo(1) end)
try("dofile", function() dofile("x.lua") end)
try("loadfile", function() loadfile("x.lua") end)
try("bytecode", function() assert(load(string.dump(function() end))) end)
try("text load", function() assert(load("return 1"))() end)
try("parent folder", function() vh.write_file("../escape.txt", "x") end)
try("absolute path", function() vh.read_file("C:\\Windows\\win.ini") end)
try("subfolder", function() vh.write_file("sub\\x.txt", "x") end)
try("device", function() vh.write_file("CON", "x") end)
try("own file", function() vh.write_file("ok.txt", "fine") end)
try("unknown native", function() vh.native("ENTITY::NO_SUCH_NATIVE") end)
try("wrong argument count", function() vh.native("PLAYER::PLAYER_PED_ID", 1) end)
vh.notify("sandbox " .. table.concat(r, " "))
)");
    // A finalizer that calls the game when the state closes (a reload, or a DLL unload off the script thread).
    put(L"scripts\\zgc\\main.lua", "setmetatable({}, {__gc = function() vh.native('PLAYER::PLAYER_PED_ID') end})\n");
    put(L"scripts\\zloop\\main.lua", "vh.page('Loop'):action('Spin', function() while true do end end)\n");
    put(L"scripts\\zmem\\main.lua", "vh.page('Mem'):action('Eat', function() local t = {} for i = 1, 1e9 do t[i] = string.rep('x', 1000) .. i end end)\n");
    put(L"scripts\\zexec\\main.lua", "vh.on_frame(function() os.execute('echo x > C:\\\\Windows\\\\Temp\\\\vh-luatest-os-execute.txt') end)\n");

    FakeGame g;
    g.results[0x6471F11FF69D8A77ull] = {5, 6};  // PLAYER_PED_ID: entity 5:6
    float xyz[4] = {10.5f, -20.25f, 30.f, 0};
    uint64_t v2[2];
    memcpy(v2, xyz, 16);
    g.results[0x6C660BB25792A0F9ull] = {v2[0], v2[1]};  // GET_ENTITY_COORDS
    lh::Host h(g);

    // ---- load
    int running = h.loadAll(scripts);
    check("load: the mods with a main.lua are listed (not noscript)", h.mods().size() == 10, std::to_string(h.mods().size()));
    lh::Mod* alpha = find(h, "alpha");
    check("load: alpha runs, with its manifest", alpha && alpha->on && alpha->name == "Alpha Mod" && alpha->version == "1.2.3" &&
                                                  alpha->author == "Tester");
    check("load: alpha's main.lua ran", g.noted("alpha Alpha Mod 1.2.3 on 0.9.0"));
    check("load: alpha made 2 pages with its items", alpha && alpha->pages.size() == 2 && alpha->pages[0].items.size() == 11);
    check("load: a mod that needs a newer ViceHook is not run", !find(h, "newer")->on && !g.noted("newer ran") &&
                                                                 find(h, "newer")->error.find("needs ViceHook 9.0.0") != std::string::npos);
    check("load: the log counts the mods", g.logged("Lua mods: ") && running == 7, std::to_string(running));
    check("load: the menu is told to build the pages", h.takeDirty());

    // ---- error isolation: file and line in the log, the mod alone turned off
    check("error: a syntax error turns delta off with file and line", !find(h, "delta")->on && g.logged("delta/main.lua:2:"));
    check("error: an error at load turns epsilon off with file and line", !find(h, "epsilon")->on && g.logged("epsilon/main.lua:3:"));
    check("error: the player is told", g.noted("Lua mod epsilon turned off: epsilon/main.lua:3:"));
    for (int i = 0; i < 5; i++) h.frame();
    check("error: gamma fails on its third frame, with file and line", !find(h, "gamma")->on && g.logged("gamma/main.lua:5: boom"));
    check("error: the log has a traceback", g.logged("stack traceback"));
    check("error: gamma's pages are gone from the menu", find(h, "gamma")->pages.empty());
    h.select(h.generation(), 0, 0, 4);  // alpha: Frames
    check("error: alpha still runs every frame", g.noted("frames 5"));

    // ---- the sandbox
    std::string box;
    for (auto& n : g.notes)
        if (n.rfind("sandbox ", 0) == 0) box = n;
    for (const char* blocked : {"os.execute", "io.open", "io.popen", "package.loadlib", "require", "debug", "dofile",
                                "loadfile", "bytecode", "parent folder", "absolute path", "subfolder", "device",
                                "unknown native", "wrong argument count"})
        check((std::string("sandbox blocks ") + blocked).c_str(), box.find(std::string(blocked) + "=blocked") != std::string::npos, box);
    check("sandbox allows a text chunk and the mod's own file",
          box.find("text load=allowed") != std::string::npos && box.find("own file=allowed") != std::string::npos);
    check("sandbox: nothing was written outside the mod folder", !exists(scripts + L"\\escape.txt") && !exists(g_root + L"\\escape.txt"));
    check("sandbox: the mod's own file is in its folder", exists(scripts + L"\\sandbox\\ok.txt"));
    check("sandbox: os.execute in a frame turns zexec off", !find(h, "zexec")->on && g.logged("zexec/main.lua:1:"));
    check("sandbox: os.execute never ran", !exists(std::wstring(marker.begin(), marker.end())));

    // ---- menu items, natives, hotkeys, files
    uint32_t gen = h.generation();
    h.select(gen, 0, 0, 0);
    h.select(gen, 0, 0, 0);
    check("item: an action runs", g.noted("ran 2"));
    *alpha->pages[0].items[1].on = true;
    h.select(gen, 0, 0, 1);
    check("item: a toggle gets its new state", g.noted("flag true"));
    check("item: a choice starts where the mod said", *alpha->pages[0].items[2].value == 1);
    *alpha->pages[0].items[2].value = 2;
    h.select(gen, 0, 0, 2);
    check("item: a choice gets its 1-based option", g.noted("picked 3"));
    check("item: a link names the other page", alpha->pages[0].items[3].kind == lh::Item::LINK && alpha->pages[0].items[3].page == 1);
    check("hotkey: F7 is bound", h.bound(VK_F7) && !h.bound(VK_F8));
    check("hotkey: F7 runs the mod's function", h.hotkey(VK_F7) && g.noted("F7 pressed"));
    g.calls.clear();
    h.select(gen, 0, 0, 7);  // Natives
    check("native: an entity and a vector come back", g.noted("at 10.5 -20.2 30.0 true"));
    check("native: the arguments are cells (entity: two, BOOL, float)",
          g.calls.size() == 3 && g.calls[1].second == std::vector<uint64_t>{5, 6, 1} &&
              g.calls[2].second.size() == 3 && g.calls[2].second[2] == 0x3FC00000ull);
    h.select(gen, 0, 0, 8);  // Spawn
    check("spawn, model and parts reach the game", g.noted("spawned Test car vehicle 2 parts true nil") && g.spawned.size() == 1);
    check("parts: the full list flag, remove_part, the game session",
          g.noted("full true removed true false session 1234567890"));
    check("change model: a ped key goes to the game, another key is refused, and back",
          g.noted("model true false back true") && g.changes == 1 && g.backs == 1);
    h.select(gen, 0, 0, 5);   // Save
    h.select(gen, 0, 0, 6);   // Load
    check("file: written and read back in the mod's folder", g.noted("file count=2") && exists(scripts + L"\\alpha\\data.txt"));
    h.select(gen, 0, 0, 9);   // Ask
    std::string title, start;
    check("ask_text: the menu is asked for a name", h.takeAsk(&title, &start) && title == "Name it" && start == "start");
    h.answer("My car");
    check("ask_text: the mod gets the text", g.noted("named My car"));
    h.select(gen, 0, 0, 10);  // Open
    size_t om, op;
    check("page:open and vh.back reach the menu", h.takeOpen(&om, &op) && om == 0 && op == 1 && h.takeBack());
    lh::Mod* loop = find(h, "zloop");
    h.select(gen, index(h, "zloop"), 0, 0);
    check("limit: an endless loop is stopped and the mod turned off, at its line", loop && !loop->on && g.logged("zloop/main.lua:1: ran too long"));
    lh::Mod* mem = find(h, "zmem");
    h.select(gen, index(h, "zmem"), 0, 0);
    check("limit: a mod that eats memory is turned off", mem && !mem->on && g.logged("not enough memory"));
    check("limit: alpha is still on", alpha->on);

    size_t before = g.calls.size();
    // ---- reload: a changed main.lua, its file kept; the old menu's items do nothing
    put(L"scripts\\alpha\\main.lua", "vh.notify('alpha v2 read ' .. vh.read_file('data.txt'))\nvh.page('Alpha v2'):info('new')\n");
    put(L"scripts\\gamma\\main.lua", "vh.notify('gamma fixed')\n");
    g.notes.clear();
    running = h.loadAll(scripts);
    check("reload: a closing mod's __gc does not reach the game", g.calls.size() == before);
    alpha = find(h, "alpha");
    check("reload: the new main.lua runs and reads the kept file", g.noted("alpha v2 read count=2"));
    check("reload: alpha's pages are the new ones", alpha->pages.size() == 1 && alpha->pages[0].title == "Alpha v2");
    check("reload: a fixed mod runs again", find(h, "gamma")->on && g.noted("gamma fixed"));
    check("reload: hotkeys of the old load are gone", !h.bound(VK_F7));
    g.notes.clear();
    h.select(gen, 0, 0, 0);
    check("reload: an item of the old menu does nothing", g.notes.empty() && h.generation() != gen);

    // ---- vh.draw, vh.texture, vh.text_width (a host of their own, so the counts above stay)
    std::wstring drawDir = g_root + L"\\drawing";
    CreateDirectoryW(drawDir.c_str(), nullptr);
    put(L"drawing\\hud\\icon.png", "not really a png");
    put(L"drawing\\hud\\main.lua", R"(
local icon, none = vh.texture("icon.png"), vh.texture("none.png")
vh.notify("textures " .. tostring(icon) .. " " .. tostring(none) .. " width " .. vh.text_width("abcd", 0.5))
vh.on_frame(function()
  vh.draw.rect(0.1, 0.2, 0.3, 0.4, 0x11223344)
  vh.draw.line(0.1, 0.2, 0.3, 0.4, 0.005, 0xFF8000FF)
  vh.draw.poly({0.1, 0.1, 0.2, 0.1, 0.15, 0.3}, 0x00FF00FF)
  vh.draw.text("hello", 0.5, 0.5, 0.04, 0xFFFFFFFF)
  vh.draw.text("right", 0.9, 0.5, 0.04, 0xFFFFFFFF, 2, 4)
  vh.draw.image(icon, 0.1, 0.1, 0.05)
  vh.draw.image(icon, 0.1, 0.1, 0.05, 0.08, 0.5)
end)
local r = {}
local function try(name, f) local ok = pcall(f) r[#r + 1] = name .. "=" .. (ok and "allowed" or "blocked") end
try("poly of 2 points", function() vh.draw.poly({0, 0, 1, 1}, 0xFF) end)
try("poly of 65 points", function() local t = {} for i = 1, 130 do t[i] = 0 end vh.draw.poly(t, 0xFF) end)
try("poly odd count", function() vh.draw.poly({0, 0, 1, 1, 1}, 0xFF) end)
try("poly not numbers", function() vh.draw.poly({0, 0, 1, "x", 1, 1}, 0xFF) end)
try("align 3", function() vh.draw.text("x", 0, 0, 0.1, 0xFF, 3) end)
try("font 6", function() vh.draw.text("x", 0, 0, 0.1, 0xFF, 0, 6) end)
try("colour not an integer", function() vh.draw.rect(0, 0, 1, 1, 0.5) end)
try("texture outside the folder", function() vh.texture("../icon.png") end)
try("texture in a subfolder", function() vh.texture("sub\\icon.png") end)
vh.notify("drawing " .. table.concat(r, " "))
local function both(a, b) return tostring(a) .. "/" .. tostring(b) end
vh.notify("game pictures " .. both(vh.texture("game-picture:GRID_SML_L_VEH_FLAMINGO")) .. " " ..
  both(vh.texture("game-picture:#0132d0f02d2ee1ee")) .. " " .. both(vh.texture("game-picture:SLOW")) .. " " ..
  both(vh.texture("game-picture:NONE")))
)");
    {
        FakeGame dg;
        lh::Host dh(dg);
        dh.loadAll(drawDir);
        dh.frame();
        check("draw: a mod's picture gets a texture id, a missing one nil, text_width the game's",
              dg.noted("textures 3 nil width 2.0"), dg.notes.empty() ? "" : dg.notes[0]);
        check("draw: rect", dg.drew("rect 0.10 0.20 0.30 0.40 11223344"));
        check("draw: line", dg.drew("line 0.10 0.20 0.30 0.40 0.005 FF8000FF"));
        check("draw: poly of 3 points", dg.drew("poly 3 0.10 0.30 00FF00FF"));
        check("draw: text left in font 0 by default", dg.drew("text hello 0.50 0.50 0.04 FFFFFFFF 0 0"));
        check("draw: text right-aligned in font 4", dg.drew("text right 0.90 0.50 0.04 FFFFFFFF 2 4"));
        check("draw: image with its aspect kept and full opacity by default", dg.drew("image 3 0.10 0.10 0.05 0.00 1.00"));
        check("draw: image stretched at half opacity", dg.drew("image 3 0.10 0.10 0.05 0.08 0.50"));
        std::string res;
        for (auto& n : dg.notes)
            if (n.rfind("drawing ", 0) == 0) res = n;
        for (const char* bad : {"poly of 2 points", "poly of 65 points", "poly odd count", "poly not numbers", "align 3",
                                "font 6", "colour not an integer", "texture outside the folder", "texture in a subfolder"})
            check((std::string("draw: refused: ") + bad).c_str(), res.find(std::string(bad) + "=blocked") != std::string::npos, res);
        check("draw: the mod is still on after its refused calls", dh.mods().size() == 1 && dh.mods()[0]->on);
        check("draw: vh.texture takes a game picture by name or key, says pending while the store opens, nil without one",
              dg.noted("game pictures 7/nil 8/nil nil/pending nil/no such picture"));
    }

    // ---- input: vh.key_down, key_pressed, on_key, pad, mouse, block_input
    std::wstring inDir = g_root + L"\\input";
    CreateDirectoryW(inDir.c_str(), nullptr);
    put(L"input\\keys\\main.lua", R"(
local seen = {}
vh.on_key(function(name, down) seen[#seen + 1] = name .. (down and "+" or "-") end)
vh.on_frame(function()
  vh.notify(string.format("frame K down %s pressed %s; F7 down %s", tostring(vh.key_down("K")), tostring(vh.key_pressed("k")),
    tostring(vh.key_down("F7"))))
  if #seen > 0 then vh.notify("keys " .. table.concat(seen, " ")) seen = {} end
end)
local keys = vh.page("Keys")
keys:action("Pad", function()
  local p = vh.pad()
  if not p then return vh.notify("no pad") end
  vh.notify(string.format("pad a %s b %s up %s lx %.2f ly %.2f lt %.2f rt %.2f buttons %d", tostring(p.a), tostring(p.b),
    tostring(p.up), p.lx, p.ly, p.lt, p.rt, p.buttons))
end)
keys:action("Mouse", function()
  local m = vh.mouse()
  vh.notify(string.format("mouse %.2f %.2f %s %s %s %s", m.x, m.y, tostring(m.inside), tostring(m.left), tostring(m.right),
    tostring(m.middle)))
end)
keys:action("Block", function()
  vh.block_input("keyboard") vh.block_input("pad") vh.block_input("W")
  vh.notify("unknown key " .. tostring(pcall(vh.block_input, "NOPE")) .. " " .. tostring(pcall(vh.key_down, "NOPE")))
end)
)");
    {
        FakeGame ig;
        lh::Host ih(ig);
        ih.loadAll(inDir);
        auto last = [&](const char* prefix) {
            for (auto it = ig.notes.rbegin(); it != ig.notes.rend(); ++it)
                if (it->rfind(prefix, 0) == 0) return *it;
            return std::string();
        };
        ih.key('K', true, false);
        ih.frame();
        check("input: key_down and key_pressed in the frame after K went down",
              last("frame") == "frame K down true pressed true; F7 down false", last("frame"));
        check("input: on_key gets the key by its ViceMenu.ini name", last("keys") == "keys K+", last("keys"));
        ig.notes.clear();
        ih.frame();
        check("input: key_pressed only in that one frame, key_down while held",
              last("frame") == "frame K down true pressed false; F7 down false", last("frame"));
        ih.key('K', false, false);
        ih.key(VK_F7, true, true);  // the menu has it (open, or typing)
        ih.frame();
        check("input: on_key gets K going up, and nothing of a key the menu had", last("keys") == "keys K-", last("keys"));
        check("input: key_down still sees a key the menu had", last("frame") == "frame K down false pressed false; F7 down true",
              last("frame"));
        ih.select(ih.generation(), 0, 0, 0);
        check("input: pad is nil without a pad", last("no pad") == "no pad");
        ig.hasPad = true;
        ig.padState.buttons = 0x1000 | 0x0001;  // A, d-pad up
        ig.padState.thumbLX = 32767, ig.padState.thumbLY = -32768, ig.padState.leftTrigger = 255;
        ih.select(ih.generation(), 0, 0, 0);
        check("input: pad buttons, sticks -1..1, triggers 0..1",
              last("pad") == "pad a true b false up true lx 1.00 ly -1.00 lt 1.00 rt 0.00 buttons 4097", last("pad"));
        ih.select(ih.generation(), 0, 0, 1);
        check("input: mouse position and buttons", last("mouse") == "mouse 0.25 1.50 false true false true", last("mouse"));
        ih.select(ih.generation(), 0, 0, 2);
        check("input: block_input keyboard, pad and one key",
              ig.blocks.size() == 3 && ig.blocks[0] == std::make_pair(1u, 0) && ig.blocks[1] == std::make_pair(2u, 0) &&
                  ig.blocks[2] == std::make_pair(0u, static_cast<int>('W')));
        check("input: an unknown key name is an error", last("unknown key") == "unknown key false false", last("unknown key"));
    }

    // ---- built-in mods (addBuiltin): loaded from memory, a folder of the same name replaces one, vh.store makes its folder
    {
        std::wstring bDir = g_root + L"\\builtin";
        CreateDirectoryW(bDir.c_str(), nullptr);
        static const char kManifest[] = "name = Clock\nversion = 1.0.0\n";
        static const char kMain[] = "vh.page('Clock'):action('Tick', function() end)\nvh.store.set('n', 1)\nvh.notify('built in')\n";
        FakeGame bg;
        lh::Host bh(bg);
        bh.addBuiltin("clock", kManifest, kMain);
        bh.addBuiltin("other", kManifest, "vh.notify('other built in')\n");
        put(L"builtin\\other\\main.lua", "vh.notify('other from its folder')\n");
        const int bRunning = bh.loadAll(bDir);
        lh::Mod* clock = bh.find("clock");
        lh::Mod* other = bh.find("other");
        check("built-in: loads from memory, with its manifest's name, and keeps its store in scripts\\clock",
              bRunning == 2 && clock && clock->builtin() && clock->name == "Clock" && clock->pages.size() == 1 &&
                  bg.noted("built in") && exists(bDir + L"\\clock\\store.json"));
        check("built-in: a folder of its name runs in its place", other && !other->builtin() && bg.noted("other from its folder") &&
                                                                     !bg.noted("other built in", true));
        bh.setOff({"clock"});
        bh.loadAll(bDir);
        clock = bh.find("clock");
        check("off: a mod switched off is listed, its manifest read, and not run", clock && !clock->on && clock->switchedOff &&
                                                                                    clock->name == "Clock" && clock->pages.empty());
        bh.setOff({});
        bh.loadAll(bDir);
        check("off: switched on again, it runs", bh.find("clock") && bh.find("clock")->on);
    }

    // ---- time: vh.after, vh.every, vh.cancel, vh.wait, vh.game_time
    std::wstring timeDir = g_root + L"\\time";
    CreateDirectoryW(timeDir.c_str(), nullptr);
    put(L"time\\clock\\main.lua", R"(
vh.after(100, function() vh.notify("after 100") end)
local n = 0
local id = vh.every(50, function() n = n + 1 vh.notify("every " .. n) end)
vh.after(0, function()
  vh.notify("step 1")
  vh.wait(200)
  vh.notify("step 2 at " .. vh.ticks())
  vh.wait()
  vh.notify("step 3 at " .. vh.ticks())
end)
vh.page("Clock"):action("Stop", function() vh.notify("cancel " .. tostring(vh.cancel(id)) .. " " .. tostring(vh.cancel(id))) end)
vh.notify("wait outside " .. tostring(pcall(vh.wait, 10)))
vh.notify("game time " .. vh.game_time())
vh.notify("bad times " .. tostring(pcall(vh.every, 0, print)) .. " " .. tostring(pcall(vh.after, -1, print)))
)");
    put(L"time\\later\\main.lua", "vh.after(10, function()\n  vh.wait(10)\n  error('late boom')\nend)\n");
    put(L"time\\spin\\main.lua", "vh.after(0, function() vh.wait(5) while true do end end)\n");
    {
        FakeGame tg;
        tg.results[0x582C0998B0981713ull] = {123456};
        lh::Host th(tg);
        th.loadAll(timeDir);
        auto count = [&](const std::string& s) {
            int c = 0;
            for (auto& n : tg.notes) c += n == s;
            return c;
        };
        check("time: vh.wait outside a timer is an error", tg.noted("wait outside false"));
        check("time: vh.game_time is the game's timer", tg.noted("game time 123456"));
        check("time: every 0 ms and a negative time are errors", tg.noted("bad times false false"));
        th.frame();  // now 1000: after(0) runs to its wait
        check("time: after(0) runs in the next frame and stops at vh.wait", tg.noted("step 1") && !tg.noted("step 2", true));
        tg.now = 1060, th.frame();
        check("time: every(50) ran once at 1060, after(100) not yet", count("every 1") == 1 && !tg.noted("after 100"));
        tg.now = 1100, th.frame();
        check("time: after(100) ran once", count("after 100") == 1 && tg.noted("every 2"));
        tg.now = 1200, th.frame();
        check("time: vh.wait(200) went on at 1200", tg.noted("step 2 at 1200") && !tg.noted("step 3", true));
        tg.now = 1201, th.frame();
        check("time: vh.wait() goes on in the next frame", tg.noted("step 3 at 1201"));
        tg.now = 1300, th.frame();
        check("time: after ran only once", count("after 100") == 1);
        check("time: a timer's error turns its mod off with file and line, after its wait",
              !th.mods()[1]->on && tg.logged("later/main.lua:3: late boom"));
        check("time: an endless loop in a timer, after a wait, is stopped and its mod turned off",
              !th.mods()[2]->on && tg.logged("spin/main.lua:1: ran too long"));
        check("time: the other mod runs on", th.mods()[0]->on);
        th.select(th.generation(), 0, 0, 0);
        check("time: vh.cancel stops an every timer, and says false the second time", tg.noted("cancel true false"));
        const size_t everies = tg.notes.size();
        tg.now = 2000, th.frame();
        check("time: a cancelled timer stays quiet", tg.notes.size() == everies);
    }

    // ---- vh.json and events: vh.on, vh.off, vh.emit
    std::wstring evDir = g_root + L"\\events";
    CreateDirectoryW(evDir.c_str(), nullptr);
    put(L"events\\json\\main.lua", R"(
local e = vh.json.encode
vh.notify("enc " .. e({1, 2, "x"}) .. " " .. e({}) .. " " .. e(true) .. " " .. e(nil) .. " " .. e(1.5) .. " " .. e(3.0) ..
  " " .. e("a\"b\n\1") .. " " .. e({k = {1}}))
local t = vh.json.decode('{"a":[1,2.5,"s\\u00e9\\ud83d\\ude00",true,null,{"b":{}}],"n":-3e2}')
vh.notify(string.format("dec %d %s %s %s %s %s %s", t.a[1], tostring(t.a[2]), t.a[3], tostring(t.a[4]), tostring(t.a[5]),
  type(t.a[6].b), tostring(t.n)))
local bad = {}
for _, s in ipairs({"{", "[1,]", "{'a':1}", "1 2", "\"\\x\"", "nul", "\"\\ud800\"", string.rep("[", 70) .. string.rep("]", 70)}) do
  local v, why = vh.json.decode(s)
  bad[#bad + 1] = (v == nil and why and "nil" or "?")
end
vh.notify("badjson " .. table.concat(bad, ","))
local enc = {}
for _, v in ipairs({function() end, {[1] = 1, [3] = 3}, {1, x = 2}, 0/0}) do enc[#enc + 1] = tostring(pcall(e, v)) end
local deep = {} local d = deep for i = 1, 70 do d[1] = {} d = d[1] end
enc[#enc + 1] = tostring(pcall(e, deep))
vh.notify("bad enc " .. table.concat(enc, ","))
)");
    put(L"events\\talk\\main.lua", R"(
local got = {}
local ping = vh.on("ping", function(name, v) got[#got + 1] = name .. ":" .. vh.json.encode(v) end)
vh.on("*", function(name, v) if name ~= "ping" and name ~= "mod_loaded" then got[#got + 1] = "*" .. name .. ":" .. (type(v) == "table" and "table" or tostring(v)) end end)
vh.on("mod_loaded", function(_, v) got[#got + 1] = "loaded " .. v.mod end)
vh.on_frame(function() if #got > 0 then vh.notify("got " .. table.concat(got, " ")) got = {} end end)
local p = vh.page("Talk")
p:action("Ping", function() vh.notify("emit " .. tostring(vh.emit("ping", {n = 1, list = {"a"}}))) end)
p:action("Off", function() vh.notify("off " .. tostring(vh.off(ping)) .. " " .. tostring(vh.off(ping))) end)
p:action("Bad", function()
  vh.notify("bad emit " .. tostring(pcall(vh.emit, "*")) .. " " .. tostring(pcall(vh.emit, "x y")) .. " " ..
    tostring(pcall(vh.emit, "big", string.rep("x", 40000))) .. " " .. tostring(pcall(vh.on, "", print)))
end)
)");
    {
        FakeGame eg;
        lh::Host eh(eg);
        eh.loadAll(evDir);
        auto last = [&](const char* prefix) {
            for (auto it = eg.notes.rbegin(); it != eg.notes.rend(); ++it)
                if (it->rfind(prefix, 0) == 0) return *it;
            return std::string();
        };
        check("json: encode lists, an empty table, values, floats that stay floats, escapes, objects",
              last("enc") == "enc [1,2,\"x\"] [] true null 1.5 3.0 \"a\\\"b\\n\\u0001\" {\"k\":[1]}", last("enc"));
        check("json: decode objects, lists, numbers, \\u escapes with a surrogate pair, true, null, nesting",
              last("dec") == "dec 1 2.5 s\xC3\xA9\xF0\x9F\x98\x80 true nil table -300.0", last("dec"));
        check("json: bad JSON gives nil and a reason, never an error (8 kinds, 70 deep among them)",
              last("badjson") == "badjson nil,nil,nil,nil,nil,nil,nil,nil", last("badjson"));
        check("json: a function, a list with a hole, mixed keys, nan and 70 deep are errors to encode",
              last("bad enc") == "bad enc false,false,false,false,false", last("bad enc"));
        check("events: a mod with a \"*\" handler wants the mission events (ViceMenu subscribes them for it)",
              eh.wantsEvent("mission_started") && eh.wantsEvent("mission_ended"));
        {
            FakeGame ng;
            lh::Host none(ng);
            check("events: with no handlers, no mod wants the mission events", !none.wantsEvent("mission_started"));
        }
        eh.frame();
        check("events: mod_loaded reaches the mods (without a bus, from the host itself)",
              last("got") == "got loaded json loaded talk", last("got"));
        eh.select(eh.generation(), 1, 0, 0);
        check("events: vh.emit without a bus still reaches this host's mods, and says true", last("emit") == "emit true");
        eh.frame();
        check("events: vh.on gets the name and the payload as a Lua value", last("got") == "got ping:{\"list\":[\"a\"],\"n\":1}" ||
              last("got") == "got ping:{\"n\":1,\"list\":[\"a\"]}", last("got"));
        eh.event("wanted_changed", "{\"level\":2,\"was\":0}");
        eh.event("plain", "not json");
        eh.frame();
        check("events: from the bus to \"*\": a JSON payload decoded, other text as it is",
              last("got") == "got *wanted_changed:table *plain:not json", last("got"));
        eh.select(eh.generation(), 1, 0, 1);
        check("events: vh.off once", last("off") == "off true false");
        eh.select(eh.generation(), 1, 0, 0);
        eh.frame();
        check("events: an off handler is not called", last("got") != "got ping:{\"list\":[\"a\"],\"n\":1}" || eg.notes.back().rfind("got", 0) != 0);
        eh.select(eh.generation(), 1, 0, 2);
        check("events: \"*\" or a bad name can't be emitted, a payload over 32 KiB is refused, an empty name to vh.on",
              last("bad emit") == "bad emit false false false false", last("bad emit"));
        eg.bus = true;
        eh.select(eh.generation(), 1, 0, 0);
        check("events: with a bus, vh.emit sends the name and JSON to it", last("emit") == "emit true" && !eg.emitted.empty() &&
              eg.emitted.back().rfind("ping {", 0) == 0, eg.emitted.empty() ? "" : eg.emitted.back());
        eh.loadAll(evDir);
        check("events: a reload sends mods_reloading, then mod_loaded for each mod, onto the bus",
              eg.emitted.size() >= 4 && eg.emitted[eg.emitted.size() - 3] == "mods_reloading {}" &&
                  eg.emitted.back() == "mod_loaded {\"mod\":\"talk\"}", eg.emitted.back());
    }

    // ---- vh.store: values in store.json survive a reload and a restart; a bad file never stops the mod
    std::wstring stDir = g_root + L"\\store";
    CreateDirectoryW(stDir.c_str(), nullptr);
    put(L"store\\keep\\main.lua", R"(
local n = vh.store.get("runs", 0) + 1
vh.store.set("runs", n)
vh.store.set("cfg", {speed = 2, list = {1, 2}, name = "x"})
local cfg = {a = 1}
vh.store.set("copy", cfg)
cfg.a = 2
vh.store.set("gone", true)
vh.store.delete("gone")
vh.notify(string.format("runs %d cfg %d %d %s missing %s %s copy %d gone %s", n, vh.store.get("cfg").speed,
  vh.store.get("cfg").list[2], vh.store.get("cfg").name, tostring(vh.store.get("missing")), vh.store.get("missing", "def"),
  vh.store.get("copy").a, tostring(vh.store.get("gone"))))
vh.notify("store errors " .. tostring(pcall(vh.store.set, "f", print)) .. " " .. tostring(pcall(vh.store.set, "", 1)) ..
  " " .. tostring(pcall(vh.store.get, string.rep("k", 257))))
)");
    {
        auto runs = [&](FakeGame& g) {
            for (auto it = g.notes.rbegin(); it != g.notes.rend(); ++it)
                if (it->rfind("runs ", 0) == 0) return *it;
            return std::string();
        };
        FakeGame sg;
        {
            lh::Host sh(sg);
            sh.loadAll(stDir);
            check("store: set and get, a default, a copy is stored, delete",
                  runs(sg) == "runs 1 cfg 2 2 x missing nil def copy 1 gone nil", runs(sg));
            check("store: a function, an empty key and a 257-byte key are errors",
                  sg.noted("store errors false false false"));
            sh.loadAll(stDir);
            check("store: values survive Reload Lua mods", runs(sg).rfind("runs 2 ", 0) == 0, runs(sg));
        }
        lh::Host sh2(sg);
        sh2.loadAll(stDir);
        check("store: values survive a restart (a new host)", runs(sg).rfind("runs 3 ", 0) == 0, runs(sg));
        put(L"store\\keep\\store.json", "{\"runs\": 41, broken");
        sh2.loadAll(stDir);
        check("store: a broken store.json is kept as store.json.bad, the mod still loads with an empty store",
              runs(sg).rfind("runs 1 ", 0) == 0 && sh2.mods()[0]->on && exists(stDir + L"\\keep\\store.json.bad") &&
                  sg.logged("store.json could not be read"), runs(sg) + " / " + sh2.mods()[0]->error);
        put(L"store\\keep\\store.json", "[1, 2]");
        sh2.loadAll(stDir);
        check("store: a store.json that is not an object is set aside too", runs(sg).rfind("runs 1 ", 0) == 0, runs(sg));
    }

    // ---- require (the mod's folder, then scripts\lib) and vh.exports / vh.import between mods
    std::wstring rqDir = g_root + L"\\require";
    CreateDirectoryW(rqDir.c_str(), nullptr);
    put(L"require\\lib\\shared.lua", "return {hello = function() return 'shared hi' end}\n");
    put(L"require\\bank\\main.lua", R"(
local balance = 0
vh.exports.deposit = function(n, note) balance = balance + n return balance, {note = note, at = balance} end
vh.exports.fail = function() error("no money") end
vh.exports.gone = function() end
vh.exports.gone = nil
local util = require("util")
vh.notify("own util " .. util.twice(4) .. " " .. util.name .. " " .. require("ui.list"))
)");
    put(L"require\\bank\\util.lua", "local name = ... return {twice = function(x) return x * 2 end, name = name}\n");
    put(L"require\\bank\\ui\\list.lua", "return 'list module'\n");
    put(L"require\\shop\\main.lua", R"(
local util = require("util")
vh.notify("util " .. tostring(util))
)");
    put(L"require\\zshop\\main.lua", R"(
local r = {}
local function try(name, f) local ok, e = pcall(f) r[#r + 1] = name .. "=" .. (ok and "allowed" or "blocked") end
try("parent", function() require("..bank.util") end)
try("slash", function() require("bank/util") end)
try("drive", function() require("C:x") end)
try("empty part", function() require("a..b") end)
try("missing", function() require("nothere") end)
vh.notify("require " .. table.concat(r, " "))
vh.notify("lib " .. require("shared").hello() .. " same " .. tostring(require("shared") == require("shared")))
local bank = vh.import("bank")
vh.notify("import missing " .. tostring(vh.import("nobank")))
vh.page("Shop"):action("Buy", function()
  local note = {"keep"}
  local bal, rec = bank.deposit(5, note)
  local bal2 = bank.deposit(10, "x")
  local ok, e = pcall(bank.fail)
  local ok2, e2 = pcall(bank.gone)
  local ok3 = pcall(bank.deposit, function() end)
  vh.notify(string.format("bank %d %d %s %s | %s %s | %s %s | %s", bal, bal2, rec.note[1], tostring(rec.note ~= note),
    tostring(ok), e:match("bank.fail failed: [^:]+:%d+: no money") or e, tostring(ok2), e2:match("exports no gone") or e2,
    tostring(ok3)))
end)
)");
    put(L"require\\bank\\nested.lua", "");
    {
        FakeGame rg;
        lh::Host rh(rg);
        rh.loadAll(rqDir);
        auto last = [&](const char* prefix) {
            for (auto it = rg.notes.rbegin(); it != rg.notes.rend(); ++it)
                if (it->rfind(prefix, 0) == 0) return *it;
            return std::string();
        };
        check("require: a module from another mod's folder is not found (each mod has its own)",
              !rh.find("shop")->on && rg.logged("shop/main.lua:2: require \"util\": no util.lua"), rg.logs.back());
        check("require: a parent folder, a slash, a drive, an empty part, a missing module are refused",
              last("require") == "require parent=blocked slash=blocked drive=blocked empty part=blocked missing=blocked", last("require"));
        check("require: scripts\\lib's modules, loaded once", last("lib") == "lib shared hi same true", last("lib"));
        check("import: an unknown mod gives nil", last("import missing") == "import missing nil");
        check("require: modules in the mod's own folder and subfolders (ui.list), given their name", last("own util") == "own util 8 util list module", last("own util"));
        rh.select(rh.generation(), 2, 0, 0);  // zshop: Buy
        check("exports: calls run in the other mod with copies; an error there is an error here; unknown and unpassable",
              last("bank") == "bank 5 15 keep true | false bank.fail failed: bank/main.lua:4: no money | false exports no gone | false",
              last("bank"));
        check("exports: the other mod stays on after its function failed", rh.find("bank")->on);
    }
    {   // examples/exports, the real files, in a copy (the bank writes store.json)
        std::wstring ex = g_root + L"\\examples";
        CreateDirectoryW(ex.c_str(), nullptr);
        bool copied = true;
        for (const wchar_t* m : {L"bank", L"shop"}) {
            CreateDirectoryW((ex + L"\\" + m).c_str(), nullptr);
            copied &= CopyFileW((std::wstring(L"examples\\exports\\") + m + L"\\main.lua").c_str(),
                                (ex + L"\\" + m + L"\\main.lua").c_str(), FALSE) != 0;
        }
        FakeGame xg;
        lh::Host xh(xg);
        xh.loadAll(ex);
        xh.select(xh.generation(), 1, 0, 0);
        xh.select(xh.generation(), 1, 0, 0);
        check("examples/exports: the shop pays into the bank through vh.import, and the bank keeps it",
              copied && xg.noted("Sold. The bank has 1000") && exists(ex + L"\\bank\\store.json"),
              xg.notes.empty() ? "no notes (run from the repo's root)" : xg.notes.back());
    }

    // ---- natives by id, buffers for pointer arguments, vh.api, vh.has, min_api, vh.joaat
    std::wstring apiDir = g_root + L"\\api";
    CreateDirectoryW(apiDir.c_str(), nullptr);
    put(L"api\\newer\\manifest.ini", "min_api = 99\n");
    put(L"api\\newer\\main.lua", "vh.notify('newer api ran')\n");
    put(L"api\\use\\manifest.ini", "min_api = 2\n");
    put(L"api\\use\\main.lua", R"(
local me = vh.native(0x6471F11FF69D8A77)
vh.notify("by id " .. tostring(me ~= nil))
local buf = vh.buffer(16)
local r = vh.native(0xF111ED, 1, 2.5, true, buf)
vh.notify(string.format("raw %d filled %d size %d", r, buf:i32(0), buf:size()))
buf:set_f32(4, 1.5) buf:set_i64(8, -2) buf:set_u8(0, 255)
vh.notify(string.format("buf %.1f %d %d %d", buf:f32(4), buf:i64(8), buf:u8(0), buf:u32(0)))
vh.notify("buf errors " .. tostring(pcall(buf.i32, buf, 13)) .. " " .. tostring(pcall(buf.i32, buf, -1)) .. " " ..
  tostring(pcall(vh.buffer, 0)) .. " " .. tostring(pcall(vh.buffer, 70000)))
vh.notify(string.format("api %d has %s %s %s %s", vh.api, tostring(vh.has("draw.rect")), tostring(vh.has("api")),
  tostring(vh.has("nope.x")), tostring(vh.has("draw.nope"))))
vh.notify(string.format("joaat %d %d %d", vh.joaat("banshee"), vh.joaat("BANSHEE"), vh.model_hash("PLAYER_ZERO")))
)");
    {
        FakeGame ag;
        ag.results[0xF111EDull] = {7};
        ag.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ah(ag);
        ah.loadAll(apiDir);
        check("api: a mod that needs a newer Lua API is not run, and says so",
              !ah.find("newer")->on && !ag.noted("newer api ran") && ah.find("newer")->error.find("needs Lua API 99") != std::string::npos);
        check("api: a mod with min_api 2 runs (and the others, with none, too)", ah.find("use")->on);
        check("natives: by id, with natives.h's signature (an entity back)", ag.noted("by id true"));
        bool cells = false;
        for (auto& c : ag.calls)
            if (c.first == 0xF111EDull) {
                float f = 0;
                memcpy(&f, &c.second[1], 4);
                cells = c.second.size() == 4 && c.second[0] == 1 && f == 2.5f && c.second[2] == 1 && c.second[3] != 0;
            }
        check("natives: an unknown id takes an integer, a float, a boolean and a buffer's address as cells", cells);
        check("natives: the game fills a buffer through its pointer; the raw result comes back", ag.noted("raw 7 filled 42 size 16"));
        check("buffer: set and read back f32, i64, u8, u32", ag.noted("buf 1.5 -2 255 255"));
        check("buffer: reads past it, a negative offset, sizes 0 and over 64 KiB are errors", ag.noted("buf errors false false false false"));
        check("api: vh.api is 2; vh.has finds functions and values, not what isn't there",
              ag.noted("api 2 has true true false false"));
        check("hash: vh.joaat lowercases (banshee 0xC1E908D2), vh.model_hash the same", ag.noted("joaat 3253274834 3253274834 225514697"));
    }

    // ---- reload on edit: only that mod, the last good version kept when the edit fails, vh.keep
    std::wstring hotDir = g_root + L"\\hot";
    CreateDirectoryW(hotDir.c_str(), nullptr);
    put(L"hot\\counter\\main.lua", "local n = (vh.kept('n') or 0) + 1\nvh.keep('n', n)\nvh.notify('counter v1 load ' .. n)\n");
    put(L"hot\\other\\main.lua", "vh.notify('other loaded')\n");
    {
        FakeGame hg;
        lh::Host hh(hg);
        hh.loadAll(hotDir);
        auto count = [&](const std::string& s) {
            int c = 0;
            for (auto& n : hg.notes) c += n.rfind(s, 0) == 0;
            return c;
        };
        hh.frame();
        check("hot: nothing reloads while the files stay as they are", count("counter v1 load") == 1 && count("other loaded") == 1);
        // A size of its own: a file system with coarse write times (CI's) can give two quick writes the same time
        put(L"hot\\counter\\main.lua", "local n = (vh.kept('n') or 0) + 1\nvh.keep('n', n)\nvh.notify('counter v2 load ' .. n)\n-- v2\n");
        hg.now += 600, hh.frame();
        check("hot: an edited main.lua reloads that mod alone, and vh.kept carries a value over",
              hg.noted("counter v2 load 2") && count("other loaded") == 1 && hg.logged("counter reloaded after its files changed"));
        const uint32_t gen = hh.generation();
        put(L"hot\\counter\\main.lua", "local n = = 1\n");
        hg.now += 600, hh.frame();
        check("hot: an edit with a syntax error leaves the last good version running, and says so",
              hh.find("counter")->on && hg.logged("did not load, so the last good version keeps running") &&
                  hg.noted("the edit did not load") && hh.generation() == gen);
        hg.now += 600, hh.frame();
        check("hot: the broken edit is not tried again until the files change", count("Lua mod counter: the edit did not load") == 1);
        put(L"hot\\counter\\util.lua", "return 3\n");
        put(L"hot\\counter\\main.lua", "local n = (vh.kept('n') or 0) + require('util')\nvh.keep('n', n)\nvh.notify('counter v3 load ' .. n)\n");
        hg.now += 600, hh.frame();
        check("hot: fixed again, it reloads (a new module too)", hg.noted("counter v3 load 5"));
    }

    // ---- game features from Lua (A10): markers, phone tiles, the story flow, saves, weapons, memory
    struct FeatureGame : FakeGame {
        std::vector<std::string> did;
        int markerAdd(Vector3 p, uint32_t s) override { return did.push_back("add " + std::to_string(int(p.x)) + " " + std::to_string(s)), 11; }
        int markerAddFor(Entity e, uint32_t s) override { return did.push_back("for " + std::to_string(e.a) + " " + std::to_string(s)), 12; }
        bool markerMove(int id, Vector3 p) override { return did.push_back("move " + std::to_string(id) + " " + std::to_string(int(p.y))), id == 11; }
        bool markerRemove(int id) override { return did.push_back("remove " + std::to_string(id)), id == 11; }
        bool markerName(int id, uint32_t label) override { return did.push_back("name " + std::to_string(id) + " " + std::to_string(label)), true; }
        bool phoneAdd(uint32_t id, uint64_t icon) override { return did.push_back("phone " + std::to_string(id) + " " + std::to_string(icon)), true; }
        int phoneShown(uint32_t id) override { return id == 5 ? 2 : -1; }
        bool flowState(VhFlow* f) override { return f->running = TRUE, f->ticking = FALSE, f->activeNodes = 3, true; }
        int flowActive(std::vector<uint32_t>* ids) override { return *ids = {7, 8, 9}, 3; }
        int flowRun(const std::string& line, std::string* out) override { return *out = "ran " + line, 1; }
        uint32_t holdSaves(uint32_t ms) override { return did.push_back("hold " + std::to_string(ms)), 4; }
        int autosaveRunning() override { return 1; }
        bool giveWeapon(Entity e, uint32_t key) override { return did.push_back("weapon " + std::to_string(e.a) + " " + std::to_string(key)), true; }
        bool memRead(uint64_t at, void* out, size_t n) override { return at == 0x1000 && (memcpy(out, "ABCD", n < 4 ? n : 4), true); }
        uint64_t gameBase() override { return 0x140000000ull; }
    };
    std::wstring ftDir = g_root + L"\\features";
    CreateDirectoryW(ftDir.c_str(), nullptr);
    put(L"features\\f\\main.lua", R"(
local me = vh.native("PLAYER::PLAYER_PED_ID")
local a = vh.marker_add({x = 3, y = 0, z = 0}, "objective")
local b = vh.marker_add_for(me)
local s = vh.flow_state()
local act = vh.flow_active()
local ok, text = vh.flow("pass 0x1234")
vh.notify(string.format("features %d %d %s %s %s %s %s|%s %d %d %d|%s %s|%s %d %s|%s %s|%s %s %d",
  a, b, tostring(vh.marker_move(a, {x = 0, y = 7, z = 0})), tostring(vh.marker_remove(b)),
  tostring(vh.marker_name(a, "CT_CONTACTS")), tostring(vh.phone_app_add(5, 0x77)), tostring(vh.phone_app_shown(5)),
  tostring(s.running), s.active, #act, act[3], tostring(ok), text,
  tostring(vh.hold_saves(5000)), vh.joaat("weapon_pistol"), tostring(vh.give_weapon(me, "weapon_pistol")),
  tostring(vh.autosave_running()), tostring(vh.phone_app_shown(6)),
  vh.mem_read(0x1000, 4), tostring(vh.mem_read(0x2000, 4)), vh.game_base()))
vh.notify("feature errors " .. tostring(pcall(vh.marker_add, {x = 0, y = 0, z = 0}, "nope")) .. " " ..
  tostring(pcall(vh.mem_read, 0x1000, 5000)) .. " " .. tostring(pcall(vh.hold_saves, -1)))
)");
    {
        FeatureGame fg;
        fg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host fh(fg);
        fh.loadAll(ftDir);
        std::string line;
        for (auto& n : fg.notes)
            if (n.rfind("features ", 0) == 0) line = n;
        check("features: markers, phone tiles, the flow, save holds, give weapon and memory reach the game from Lua",
              line == "features 11 12 true false true true 2|true 3 3 9|true ran pass 0x1234|4 453432689 true|true nil|ABCD nil 5368709120",
              line);
        bool calls = false;
        for (size_t i = 0; i + 1 < fg.did.size(); i++) calls |= fg.did[i] == "add 3 408396114" && fg.did[i + 1] == "for 5 2244253819";
        check("features: a style by name (objective) and the waypoint by default", calls);
        check("features: an unknown style, a read over 4096 bytes and a negative hold are errors",
              fg.noted("feature errors false false false"));
        fg.did.clear();
        fh.loadAll(ftDir);
        bool dropped = fg.did.size() >= 2 && fg.did[0] == "remove 11";
        check("features: a mod's markers and tiles go when it reloads (marker 11 was still there)", dropped,
              fg.did.empty() ? "" : fg.did[0]);
    }

    // ---- marker sprite, colour, size and what the game holds (B15's exports): false for an id the game doesn't know
    struct MarkerGame : FakeGame {
        std::vector<std::string> did;
        int markerAdd(Vector3, uint32_t) override { return 21; }
        bool markerSprite(int id, uint32_t s) override { return did.push_back("sprite " + std::to_string(id) + " " + std::to_string(s)), id == 21; }
        bool markerColour(int id, uint32_t c) override { return did.push_back("colour " + std::to_string(id) + " " + std::to_string(c)), id == 21; }
        bool markerScale(int id, float s) override { return did.push_back("scale " + std::to_string(id) + " " + std::to_string(int(s * 100))), id == 21; }
        bool markerInfo(int id, VhMarkerInfo* i) override { return id == 21 && (*i = VhMarkerInfo{1, 2, 3, 1.5f}, true); }
    };
    CreateDirectoryW((g_root + L"\\markers").c_str(), nullptr);
    put(L"markers\\m\\main.lua", R"(
local a = vh.marker_add({x = 0, y = 0, z = 0})
local i = vh.marker_info(a)
vh.notify(string.format("marker %s %s %s %s %s %s %s|%d %d %d %.1f|%s", tostring(vh.marker_sprite(a, 0x8A7166BC)),
  tostring(vh.marker_sprite(a, "BLIP_BANK")), tostring(vh.marker_colour(a, "red")), tostring(vh.marker_colour(a)),
  tostring(vh.marker_colour(a, 0x1234)), tostring(vh.marker_scale(a, 1.5)), tostring(vh.marker_sprite(99, 1)),
  i.style, i.sprite, i.category, i.scale, tostring(vh.marker_info(99))))
vh.notify("marker errors " .. tostring(pcall(vh.marker_colour, a, "teal")) .. " " .. tostring(pcall(vh.marker_scale, a)))
vh.notify("bank " .. vh.joaat("BLIP_BANK"))
)");
    {
        MarkerGame mg;
        lh::Host mh(mg);
        mh.loadAll(g_root + L"\\markers");
        std::string bank;
        for (auto& n : mg.notes)
            if (n.rfind("bank ", 0) == 0) bank = n.substr(5);
        check("markers: sprite, colour by name, by hash and back to the style's own, size, info; false and nil for id 99",
              mg.noted("marker true true true true true true false|1 2 3 1.5|nil"));
        const std::vector<std::string> want = {"sprite 21 2322687676", "sprite 21 " + bank, "colour 21 1241754690",
                                               "colour 21 0", "colour 21 4660", "scale 21 150", "sprite 99 1"};
        check("markers: what reaches the game (a sprite name hashed, red is its blip modifier)", mg.did == want,
              mg.did.empty() ? "" : mg.did[0]);
        check("markers: an unknown colour and a missing size are errors", mg.noted("marker errors false false"));
    }

    // ---- time-cycle variables (W6): by name or hash, nil/false for one the game doesn't have, a mod's own given back
    struct CycleGame : FakeGame {
        std::map<uint32_t, float> held;
        std::vector<uint32_t> cleared;
        uint32_t known = 0;
        bool timecycleVarGet(uint32_t v, float* out) override {
            if (v != known) return false;
            return *out = held.count(v) ? held[v] : 0.25f, true;
        }
        bool timecycleVarSet(uint32_t v, float x) override { return v == known && (held[v] = x, true); }
        void timecycleVarClear(uint32_t v) override { cleared.push_back(v), held.erase(v); }
    };
    CreateDirectoryW((g_root + L"\\cycle").c_str(), nullptr);
    put(L"cycle\\c\\main.lua", R"(
vh.notify("cycle key " .. vh.joaat("postfx_exposure"))
local before = vh.timecycle_var("postfx_exposure")
local set = vh.timecycle_var_set("postfx_exposure", -3)
local now = vh.timecycle_var(vh.joaat("postfx_exposure"))
vh.notify(string.format("cycle %.2f %s %.2f %s %s|%s", before, tostring(set), now, tostring(vh.timecycle_var("no_such_var")),
  tostring(vh.timecycle_var_set("no_such_var", 1)), tostring(pcall(vh.timecycle_var_set, "postfx_exposure"))))
vh.notify("cycle not mine " .. tostring(vh.timecycle_var_clear("color_temperature_tint")))
)");
    {
        CycleGame cg;
        lh::Host ch(cg);
        {  // the game knows postfx_exposure: learn its hash the way the mod makes it
            FakeGame probe;
            lh::Host ph(probe);
            ph.loadAll(g_root + L"\\cycle");
            for (auto& n : probe.notes)
                if (n.rfind("cycle key ", 0) == 0) cg.known = static_cast<uint32_t>(std::stoul(n.substr(10)));
        }
        ch.loadAll(g_root + L"\\cycle");
        check("timecycle: vh.timecycle_var reads, _set holds (read back), nil and false for a name the game hasn't, a missing value is an error",
              cg.noted("cycle 0.25 true -3.00 nil false|false"), cg.notes.empty() ? std::to_string(cg.known) : cg.notes[0]);
        check("timecycle: clearing a value the mod doesn't hold says false and leaves the game alone (another mod's)",
              cg.noted("cycle not mine false") && cg.cleared.empty());
        cg.cleared.clear();
        ch.loadAll(g_root + L"\\cycle");
        check("timecycle: a mod's held variable is given back when it reloads, and only that one",
              cg.cleared.size() == 1 && cg.cleared[0] == cg.known && cg.known != 0);
    }

    // ---- items and awards (W5): a count by name or hash, nil when unreadable; an award's id, nil when refused
    struct ItemGame : FakeGame {
        std::vector<std::string> did;
        int itemCount(Entity e, uint32_t item) override {
            return did.push_back("count " + std::to_string(e.a) + " " + std::to_string(item)), item == 0x28B9713Fu ? 1 : item == 7 ? -1 : 0;
        }
        uint32_t itemAward(uint32_t award) override { return did.push_back("award " + std::to_string(award)), award == 0xA7328FCCu ? 0x55u : 0; }
    };
    CreateDirectoryW((g_root + L"\\items").c_str(), nullptr);
    put(L"items\\i\\main.lua", R"(
local me = vh.native("PLAYER::PLAYER_PED_ID")
vh.notify(string.format("items %s %s %s %s %s|%s", tostring(vh.item_count(me, 0x28B9713F)), tostring(vh.item_count(me, 0xE3C07CEB)),
  tostring(vh.item_count(me, 7)), tostring(vh.item_award(0xA7328FCC)), tostring(vh.item_award("no_such_award")),
  tostring(pcall(vh.item_count, me))))
vh.notify(string.format("items hash %s %s %s %s", tostring(pcall(vh.item_count, me, 65.5)), tostring(pcall(vh.item_count, me, 0x100000001)),
  tostring(pcall(vh.timecycle_var, 1.5)), tostring(pcall(vh.text_label_get, 0x100000000))))
vh.notify("items key " .. vh.joaat("no_such_award"))
)");
    {
        ItemGame ig;
        ig.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ih(ig);
        ih.loadAll(g_root + L"\\items");
        std::string key;
        for (auto& n : ig.notes)
            if (n.rfind("items key ", 0) == 0) key = n.substr(10);
        check("items: vh.item_count gives a count (nil when unreadable), vh.item_award the game's id (nil when refused), a missing item is an error",
              ig.noted("items 1 0 nil 85 nil|false"), ig.notes.empty() ? "" : ig.notes[0]);
        const std::vector<std::string> want = {"count 5 683241791", "count 5 3821042923", "count 5 7", "award 2805108684", "award " + key};
        check("items: a fraction or a number over 32 bits is an error for an item, a time-cycle variable and a label, not a hash of its text",
              ig.noted("items hash false false false false"));
        check("items: the ped and the hashes reach the game (an award by name hashed)", ig.did == want, ig.did.empty() ? "" : ig.did[0]);
    }

    // ---- key claims (B26): a mod claims keys as itself, sees what else has them, and its claims go when it unloads
    struct KeyGame : FakeGame {
        std::vector<std::string> did;
        int next = 1;
        int inputClaim(const std::string& owner, const std::vector<int>& keys, const std::string& label) override {
            std::string k;
            for (int v : keys) k += std::to_string(v) + ",";
            did.push_back("claim " + owner + " " + k + " " + label);
            return keys.empty() ? 0 : next++;
        }
        void inputRelease(int id) override { did.push_back("release " + std::to_string(id)); }
        int inputConflicts(int id, std::string* with) override { return *with = id == 2 ? "larp: its menu" : "", id == 2; }
        std::string inputClaimsText() override { return "F7: spawn (keys)\n--\n--\n"; }
    };
    CreateDirectoryW((g_root + L"\\keys").c_str(), nullptr);
    put(L"keys\\k\\main.lua", R"(
local a, aw = vh.input_claim({0x76}, "spawn")
local b, bw = vh.input_claim({0x12, 0x50}, "duty")
local c, cw = vh.input_claim({}, "none")
local other = vh.input_release(99)
local mine = vh.input_release(a)
vh.notify(string.format("keys %s [%s] %s [%s] %s %s|%s %s|%s|%s", tostring(a), aw, tostring(b), bw, tostring(c), cw,
  tostring(other), tostring(mine), vh.input_claims(), tostring(pcall(vh.input_claim, 7))))
)");
    {
        KeyGame kg;
        {
        lh::Host kh(kg);
        kh.loadAll(g_root + L"\\keys");
        check("key claims: vh.input_claim gives an id and what else has the keys; bad keys nil and why; only the mod's own release",
              kg.noted("keys 1 [] 2 [larp: its menu] nil keys are 1 to 3 virtual-key codes, 1 to 254|false true|F7: spawn (keys)\n--\n--\n|false"),
              kg.notes.empty() ? "" : kg.notes[0]);
        }  // the host closes its mods
        const std::vector<std::string> want = {"claim k 118, spawn", "claim k 18,80, duty", "release 1", "release 2"};
        std::string got;
        for (auto& d : kg.did) got += d + "|";
        check("key claims: the mod's name and keys reach ViceHook, and its claims are released when it unloads", kg.did == want, got.c_str());
    }

    // ---- game fields (B25): read and write by name; nil and the reason when unavailable or the entity isn't one
    struct FieldGame : FakeGame {
        std::map<std::string, double> v;
        std::vector<std::string> did;
        bool gameFieldGet(Entity e, const char* name, double* out) override {
            if (e.a != 5 || !v.count(name)) return false;
            return *out = v[name], true;
        }
        bool gameFieldSet(Entity e, const char* name, double x) override {
            did.push_back(std::string(name) + "=" + std::to_string(static_cast<int>(x)) + " on " + std::to_string(e.a));
            if (e.a != 5 || !v.count(name)) return false;
            return v[name] = x, true;
        }
        int gameFieldInfo(const char* name, std::string* text) override {
            if (!strcmp(name, "vehicle.siren.state")) return *text = "unavailable: the siren code has changed", 0;
            if (v.count(name)) return *text = "a float of a vehicle", 1;
            return *text = "no game field of that name", -1;
        }
    };
    CreateDirectoryW((g_root + L"\\fields").c_str(), nullptr);
    put(L"fields\\f\\main.lua", R"(
local car = vh.native("PLAYER::PLAYER_PED_ID")
local a = vh.game_field(car, "vehicle.top_speed_modifier")
local set = vh.game_field_set(car, "vehicle.top_speed_modifier", 30)
local b = vh.game_field(car, "vehicle.top_speed_modifier")
local c, cwhy = vh.game_field(car, "vehicle.siren.state")
local d, dwhy = vh.game_field(car, "vehicle.nothing")
local ok, what = vh.game_field_info("vehicle.top_speed_modifier")
vh.notify(string.format("fields %s %s %s %s|%s %s|%s %s %s|%s", tostring(a), tostring(set), tostring(b), tostring(c), cwhy,
  tostring(d), dwhy, tostring(ok), what, tostring(pcall(vh.game_field, car))))
)");
    {
        FieldGame fg;
        fg.v["vehicle.top_speed_modifier"] = 1;
        fg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host fh(fg);
        fh.loadAll(g_root + L"\\fields");
        check("game fields: vh.game_field reads and writes by name; nil and the reason when unavailable or no such field; info says what it is",
              fg.noted("fields 1.0 true 30.0 nil|unavailable: the siren code has changed nil|no game field of that name true a float of a vehicle|false"),
              fg.notes.empty() ? "" : fg.notes[0]);
        check("game fields: the entity and the value reach the game", fg.did.size() == 1 && fg.did[0] == "vehicle.top_speed_modifier=30 on 5",
              fg.did.empty() ? "" : fg.did[0]);
    }

    // ---- bone poses (W9): a bone by tag or name (the tags W9 read from the game), one entry per (ped, tag), the mod's
    // own given back on reload, a ped that is gone left alone
    struct BoneGame : FakeGame {
        std::vector<std::string> did;
        uint64_t gone = 0;  // a ped handle that no longer exists
        bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) override {
            if (id != 0xD1F0E9882BD42914ull) return FakeGame::native(id, cells, n, ret, why);
            return ret[0] = cells[0] != gone, true;  // DOES_ENTITY_EXIST
        }
        int boneSet(Entity e, int tag, float x, float, float z) override {
            did.push_back("set " + std::to_string(e.a) + " " + std::to_string(tag) + " " + std::to_string(int(x)) + " " + std::to_string(int(z)));
            return tag == 0xD1AB || tag == 0x93F1 || tag == 0x872E;
        }
        void boneClear(Entity e, int tag) override { did.push_back("clear " + std::to_string(e.a) + " " + std::to_string(tag)); }
    };
    CreateDirectoryW((g_root + L"\\bone").c_str(), nullptr);
    put(L"bone\\b\\main.lua", R"(
local me = vh.native("PLAYER::PLAYER_PED_ID")
local other = vh.native("PLAYER::GET_PLAYER_PED", 0)
local s1 = vh.bone_rotation(me, "SKEL_L_FOREARM", 0, 0, 80)
for _ = 1, 3 do vh.bone_rotation(me, 0xD1AB, 0, 0, 80) end
local s2 = vh.bone_rotation(me, "skel_l_upperarm", 10, 0, 0)
local s3 = vh.bone_rotation(me, 0x1234, 0, 0, 1)
vh.bone_rotation(other, "SKEL_L_HAND", 0, 0, 5)
vh.notify(string.format("bone %s %s %s|%s %s %s", tostring(s1), tostring(s2), tostring(s3),
  tostring(pcall(vh.bone_rotation, me, 1.5, 0, 0, 0)), tostring(pcall(vh.bone_rotation, me, 0x10000, 0, 0, 0)),
  tostring(pcall(vh.bone_rotation, me, "SKEL_HEAD", 0, 0))))
vh.notify(string.format("bone clear %s %s", tostring(vh.bone_rotation_clear(me, "SKEL_L_UPPERARM")),
  tostring(vh.bone_rotation_clear(me, "SKEL_HEAD"))))
)");
    {
        BoneGame bg;
        bg.results[0x6471F11FF69D8A77ull] = {5, 6};
        bg.results[0x2DFE46C8D8A0DAA1ull] = {9, 6};
        lh::Host bh(bg);
        bh.loadAll(g_root + L"\\bone");
        check("bones: vh.bone_rotation says true for a bone the game turned, false for one it refused; a float tag, one over "
              "16 bits and a missing angle are errors", bg.noted("bone true true false|false false false"), bg.notes.empty() ? "" : bg.notes[0]);
        const std::vector<std::string> want = {"set 5 53675 0 80", "set 5 53675 0 80", "set 5 53675 0 80", "set 5 53675 0 80",
                                               "set 5 37873 10 0", "set 5 4660 0 1"};
        bool sets = bg.did.size() > want.size() && std::equal(want.begin(), want.end(), bg.did.begin());
        check("bones: names hash to the tags W9 read from the game (SKEL_L_FOREARM 0xD1AB, skel_l_upperarm 0x93F1)", sets,
              bg.did.empty() ? "" : bg.did[0]);
        check("bones: clearing gives back only the mod's own bone (false for one it never set)",
              bg.noted("bone clear true false") && std::count(bg.did.begin(), bg.did.end(), "clear 5 37873") == 1);
    }
    {  // the reload: the forearm set four times is given back once; a ped that is gone is left alone
        BoneGame bg;
        bg.results[0x6471F11FF69D8A77ull] = {5, 6};
        bg.results[0x2DFE46C8D8A0DAA1ull] = {9, 6};
        lh::Host bh(bg);
        bh.loadAll(g_root + L"\\bone");
        bg.did.clear();
        bg.gone = 9;
        bh.close();
        const std::vector<std::string> want = {"clear 5 53675"};
        check("bones: a closing mod gives back its own bones once each, and leaves a ped that no longer exists alone",
              bg.did == want, bg.did.empty() ? "none" : bg.did[0]);
    }

    // ---- license plates (W23): the 8 characters come back as the game gave them (the blanks kept), a set is the game's
    // yes or no (no once the plate is drawn) and the text goes through as given, an older ViceHook says so
    struct PlateGame : FakeGame {
        std::vector<std::string> did;
        bool old = false, made = true, drawn = false;
        int plateGet(Entity, std::string* t) override {
            if (old) return -1;
            if (made) *t = "AH3  76Y";
            return made;
        }
        int plateSet(Entity, const std::string& t) override {
            did.push_back(t);
            return old ? -1 : !drawn && !t.empty() && t.size() <= 8;
        }
    };
    CreateDirectoryW((g_root + L"\\plate").c_str(), nullptr);
    put(L"plate\\p\\main.lua", R"(
local car = vh.native("PLAYER::PLAYER_PED_ID")
local p, why = vh.vehicle_plate(car)
local a, awhy = vh.vehicle_plate_set(car, "kt7  42z")
local b = vh.vehicle_plate_set(car, "A\0B")
vh.notify(string.format("plate [%s] %s|%s %s|%s", tostring(p), tostring(why), tostring(a), tostring(awhy), tostring(b)))
)");
    {
        PlateGame pg;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\plate");
        check("plates: vh.vehicle_plate gives the 8 characters with the blanks kept, vh.vehicle_plate_set says true and passes the "
              "text on as given, text with a NUL in it is false without asking the game",
              pg.noted("plate [AH3  76Y] nil|true nil|false") && pg.did == std::vector<std::string>{"kt7  42z"},
              pg.notes.empty() ? "" : pg.notes[0]);
    }
    {
        PlateGame pg;
        pg.made = false;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\plate");
        check("plates: a car with no plate object yet is nil and \"no plate yet\"", pg.noted("plate [nil] no plate yet|true nil|false"),
              pg.notes.empty() ? "" : pg.notes[0]);
    }
    {
        PlateGame pg;
        pg.drawn = true;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\plate");
        check("plates: a plate the game has drawn is a false from vh.vehicle_plate_set, not hidden",
              pg.noted("plate [AH3  76Y] nil|false nil|false"), pg.notes.empty() ? "" : pg.notes[0]);
    }
    {
        PlateGame pg;
        pg.old = true;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\plate");
        check("plates: a ViceHook without the calls gives nil and \"needs a newer ViceHook\"",
              pg.noted("plate [nil] needs a newer ViceHook|nil needs a newer ViceHook|false"), pg.notes.empty() ? "" : pg.notes[0]);
    }
    // W28: vh.paint_nearest and vh.vehicle_paint_nearest
    struct PaintGame : FakeGame {
        bool old = false, refuse = false;
        std::vector<std::string> did;
        int paintNearest(bool apply, Entity, int slot, uint32_t rgb, PaintPick* out) override {
            did.push_back(std::string(apply ? "put " : "look ") + std::to_string(slot) + " " + std::to_string(rgb));
            if (old) return -1;
            if (apply && refuse) return 0;
            out->part = 0xC2526BAEu, out->colour = 0xB31B37u, out->distance = 2.5f;
            return 1;
        }
    };
    CreateDirectoryW((g_root + L"\\paint").c_str(), nullptr);
    put(L"paint\\p\\main.lua", R"(
local car = vh.native("PLAYER::PLAYER_PED_ID")
local a, b, c = vh.paint_nearest(1, 0xB31B37)
local d, e = vh.paint_nearest(1, "#b31b37")
local f, g = vh.paint_nearest(6, 0)
local h, i, j = vh.vehicle_paint_nearest(car, 3, "ff00ff")
local ok, err = pcall(vh.paint_nearest, 1, 0x1000000)
local ok2, err2 = pcall(vh.paint_nearest, 1, "pink")
vh.notify(string.format("paint %s %s %.1f|%s %s|%s %s|%s %s %.1f|%s|%s", tostring(a), tostring(b), c or -1, tostring(d), tostring(e), tostring(f), tostring(g), tostring(h), tostring(i), j or -1, tostring(ok), tostring(ok2)))
)");
    {
        PaintGame pg;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\paint");
        check("paint: vh.paint_nearest gives the part, the colour and the distance for a number or a #rrggbb string, a slot outside 1 to 5 is nil and a reason "
              "without asking the game, vh.vehicle_paint_nearest puts it on a car, and a colour out of range or not a colour is an error",
              pg.noted("paint 3260181422 11737911 2.5|3260181422 11737911|nil slot is 1 to 5 (Paint 1 to Paint 5)|3260181422 11737911 2.5|false|false") &&
                  pg.did == std::vector<std::string>{"look 1 11737911", "look 1 11737911", "put 3 16711935"},
              pg.notes.empty() ? "" : pg.notes[0]);
    }
    {
        PaintGame pg;
        pg.old = true;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\paint");
        check("paint: a ViceHook without the calls gives nil and \"needs a newer ViceHook\"",
              pg.noted("paint nil needs a newer ViceHook -1.0|nil needs a newer ViceHook|nil slot is 1 to 5 (Paint 1 to Paint 5)|nil needs a newer ViceHook -1.0|false|false"),
              pg.notes.empty() ? "" : pg.notes[0]);
    }
    {
        PaintGame pg;
        pg.refuse = true;
        pg.results[0x6471F11FF69D8A77ull] = {5, 6};
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\paint");
        check("paint: a car the game won't take the part for is nil and a reason, the lookup still works",
              pg.noted("paint 3260181422 11737911 2.5|3260181422 11737911|nil slot is 1 to 5 (Paint 1 to Paint 5)|nil the game would not put that part on this vehicle -1.0|false|false"),
              pg.notes.empty() ? "" : pg.notes[0]);
    }

    // ---- thumbnails (W19): the export's answer is the Lua answer: an id (0 is one), nil and "pending", nil and the export's
    // reason, nil and "needs a newer ViceHook"; the size defaults to 256 and the range is the export's to check
    struct ThumbGame : FakeGame {
        std::vector<std::string> did;
        bool old = false;
        int thumb(const std::string& kind, const std::string& key, int size, std::string* why) override {
            did.push_back(kind + " " + key + " " + std::to_string(size));
            if (old) return -3;
            if (kind == "ped") return *why = "no pictures of kind ped", -1;
            return key == "4892be1f9e76de37" ? (size == 128 ? -2 : 0) : 7;
        }
    };
    CreateDirectoryW((g_root + L"\\thumb").c_str(), nullptr);
    put(L"thumb\\t\\main.lua", R"(
local a, aw = vh.thumb("vehicle", "4892be1f9e76de37", 128)
local b, bw = vh.thumb("vehicle", "4892be1f9e76de37")
local c, cw = vh.thumb("weapon", "01b42dd9", 64)
local d, dw = vh.thumb("ped", "01b42dd9", 64)
vh.thumb("vehicle", "4892be1f9e76de37", 4294967552)  -- 2^32 + 256: not 256
vh.notify(string.format("thumb %s %s|%s %s|%s %s|%s %s", tostring(a), tostring(aw), tostring(b), tostring(bw), tostring(c), tostring(cw),
  tostring(d), tostring(dw)))
)");
    {
        ThumbGame tg;
        lh::Host th(tg);
        th.loadAll(g_root + L"\\thumb");
        const std::vector<std::string> want = {"vehicle 4892be1f9e76de37 128", "vehicle 4892be1f9e76de37 256", "weapon 01b42dd9 64", "ped 01b42dd9 64",
                                               "vehicle 4892be1f9e76de37 -1"};  // a size over the int range goes on as -1, not wrapped
        check("thumbs: vh.thumb gives the export's id (0 is one), nil and \"pending\" for -2, nil and the export's reason for -1; the size is 256 "
              "when left out and goes on as given", tg.noted("thumb nil pending|0 nil|7 nil|nil no pictures of kind ped") && tg.did == want,
              tg.notes.empty() ? "" : tg.notes[0]);
    }
    {
        ThumbGame tg;
        tg.old = true;
        lh::Host th(tg);
        th.loadAll(g_root + L"\\thumb");
        check("thumbs: a ViceHook without thumbGet gives nil and \"needs a newer ViceHook\"",
              tg.noted("thumb nil needs a newer ViceHook|nil needs a newer ViceHook|nil needs a newer ViceHook|nil needs a newer ViceHook"),
              tg.notes.empty() ? "" : tg.notes[0]);
    }

    // ---- the phone's screen (B14): show takes only a layer of the mod's own (a foreign one is nil and a reason, not an error),
    // hide only the mod's own, a layer freed while it is the phone's screen is taken off first, a mod's close takes its layer off
    // the phone before it frees the layer, and a ViceHook without the exports gives nil and "needs a newer ViceHook" (is_open false)
    struct PhoneGame : FakeGame {
        std::vector<std::string> did;
        bool old = false, open = true;
        int next = 4;
        int layerBegin(int l) override { return l ? l : next++; }
        void layerEnd() override {}
        void layerFree(int l) override { did.push_back("free " + std::to_string(l)); }
        int phoneShow(int l) override { did.push_back("show " + std::to_string(l)); return old ? -1 : 1; }
        int phoneOpen() override { return old ? -1 : open; }
    };
    CreateDirectoryW((g_root + L"\\phone").c_str(), nullptr);
    put(L"phone\\p\\main.lua", R"(
local foreign, why = vh.phone.show(99)
local a = vh.layer_begin()
vh.layer_end()
local shown, shownWhy = vh.phone.show(a)
local isOpen = vh.phone.is_open()
local size = vh.phone.screen()
local hid, hid2 = vh.phone.hide(), vh.phone.hide()
vh.phone.show(a)
vh.layer_free(a)
local b = vh.layer_begin()
vh.layer_end()
vh.phone.show(b)
vh.notify(string.format("phone %s %s|%s %s|%s|%d %d|%s %s", tostring(foreign), tostring(why), tostring(shown), tostring(shownWhy), tostring(isOpen), size.w, size.h, tostring(hid), tostring(hid2)))
)");
    {
        PhoneGame pg;
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\phone");
        const std::vector<std::string> want = {"show 4", "show 0", "show 4", "show 0", "free 4", "show 5"};
        check("phone: vh.phone.show takes a layer of the mod's own (a foreign one is nil and a reason), is_open and screen answer, hide is the mod's own, "
              "a layer freed on the phone comes off first", pg.noted("phone nil that isn't one of this mod's layers (vh.layer_begin makes one)|true nil|true|512 1024|true false") && pg.did == want,
              pg.notes.empty() ? "" : pg.notes[0]);
        pg.did.clear();
        ph.close();
        const std::vector<std::string> wantClose = {"show 0", "free 5"};
        check("phone: a mod's close takes its layer off the phone before it frees the layer", pg.did == wantClose, pg.did.empty() ? "none" : pg.did[0]);
    }
    {
        PhoneGame pg;
        pg.old = true;
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\phone");
        check("phone: a ViceHook without the exports gives nil and \"needs a newer ViceHook\", is_open is false",
              pg.noted("phone nil that isn't one of this mod's layers (vh.layer_begin makes one)|nil needs a newer ViceHook|false|512 1024|false false"), pg.notes.empty() ? "" : pg.notes[0]);
    }

    // ---- reading the phone: vh.phone.home_apps and selected_app, the three outcomes apart
    struct PhoneReadGame : FakeGame {
        int mode = 1;  // 1 something seen, 0 nothing seen, -1 not in this ViceHook
        int phoneHome(std::vector<uint32_t>* ids) override {
            if (mode == 1) *ids = {0x11111111u, 0xA4FEB6F7u};
            return mode;
        }
        int phoneFocused(uint32_t* id) override { return mode == 1 ? (*id = 0xA4FEB6F7u, 1) : mode; }
        int phoneStatus(std::vector<uint32_t>* ids, std::vector<uint32_t>* flags) override {
            if (mode == 1) *ids = {0x11111111u, 0xA4FEB6F7u}, *flags = {0x101u, 0x100u};
            return mode;
        }
    };
    CreateDirectoryW((g_root + L"\\phoneread").c_str(), nullptr);
    put(L"phoneread\\p\\main.lua", R"(
local apps, why = vh.phone.home_apps()
local sel, selWhy = vh.phone.selected_app()
local list = {}
if apps then for i, id in ipairs(apps) do list[i] = string.format("%X", id) end end
vh.notify(string.format("phoneread %s %s|%s %s|%s", apps and ("#" .. #apps) or "nil", tostring(why), sel and string.format("%X", sel) or "nil", tostring(selWhy), table.concat(list, ",")))
local st, stWhy = vh.phone.home_status()
local rows = {}
if st then for i, t in ipairs(st) do rows[i] = string.format("%X=%s", t.id, tostring(t.badge)) end end
vh.notify(string.format("phonestat %s %s|%s", st and ("#" .. #st) or "nil", tostring(stWhy), table.concat(rows, ",")))
)");
    for (int mode : {1, 0, -1}) {
        PhoneReadGame pg;
        pg.mode = mode;
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\phoneread");
        const char* want = mode == 1   ? "phoneread #2 nil|A4FEB6F7 nil|11111111,A4FEB6F7"
                           : mode == 0 ? "phoneread #0 nil|nil nil|"
                                       : "phoneread nil needs a newer ViceHook|nil needs a newer ViceHook|";
        check(mode == 1   ? "phone: vh.phone.home_apps gives the ids and selected_app the focused one"
              : mode == 0 ? "phone: nothing seen yet is {} for home_apps and nil for selected_app, with no reason"
                          : "phone: a ViceHook without the exports gives nil and \"needs a newer ViceHook\" for both",
              pg.noted(want), pg.notes.empty() ? "" : pg.notes[0]);
        const char* wantStat = mode == 1   ? "phonestat #2 nil|11111111=true,A4FEB6F7=false"
                               : mode == 0 ? "phonestat #0 nil|"
                                           : "phonestat nil needs a newer ViceHook|";
        check(mode == 1   ? "phone: vh.phone.home_status gives each tile's id with its own badge (bit 0 of its flags)"
              : mode == 0 ? "phone: nothing seen yet is {} for home_status, with no reason"
                          : "phone: a ViceHook without the export gives nil and \"needs a newer ViceHook\" for home_status",
              pg.noted(wantStat), pg.notes.size() > 1 ? pg.notes[1] : "");
    }

    // ---- the phone's wallpaper: vh.phone.wallpaper_set and wallpaper_restore are the UI picture swap on one key, by the same rules
    struct WallGame : FakeGame {
        std::vector<std::string> did;
        bool old = false;
        int uiPictureSwap(uint64_t k, const std::string& d, const std::string& t) override {
            if (old) return -1;
            return did.push_back("ui " + std::to_string(k) + " " + d + " " + t), 1;
        }
        void uiPictureRestore(uint64_t k) override { did.push_back("uirestore " + std::to_string(k)); }
    };
    CreateDirectoryW((g_root + L"\\wall").c_str(), nullptr);
    CreateDirectoryW((g_root + L"\\wall\\a").c_str(), nullptr);
    CreateDirectoryW((g_root + L"\\wall\\b").c_str(), nullptr);
    put(L"wall\\a\\main.lua", R"(
local a, aWhy = vh.phone.wallpaper_set("vh", "magenta")
local r1, r2 = vh.phone.wallpaper_restore(), vh.phone.wallpaper_restore()
local c = vh.phone.wallpaper_set("vh", "white")
vh.notify(string.format("wall a %s %s|%s %s|%s", tostring(a), tostring(aWhy), tostring(r1), tostring(r2), tostring(c)))
local done = false
vh.on_frame(function()
  if not done then done = true vh.notify("wall a restores after b " .. tostring(vh.phone.wallpaper_restore())) end
end)
)");
    put(L"wall\\b\\main.lua", R"(
vh.notify("wall b sets " .. tostring(vh.phone.wallpaper_set("vh", "cyan")))
)");
    {
        WallGame wg;
        lh::Host wh(wg);
        wh.loadAll(g_root + L"\\wall");
        const std::string key = std::to_string(0xC58E8A5D46542B25ull);
        check("wallpaper: wallpaper_set gives true, wallpaper_restore true and then false, and a second set is held until the mod closes",
              wg.noted("wall a true nil|true false|true"), wg.notes.empty() ? "" : wg.notes[0]);
        check("wallpaper: a mod can only restore what it swapped last (another mod's set takes it over)", wg.noted("wall b sets true"), "");
        wg.did.clear();
        wh.frame();
        check("wallpaper: the first mod's restore after the second took the key says false and leaves the game alone",
              wg.noted("wall a restores after b false") && wg.did.empty(), wg.did.empty() ? "" : wg.did[0]);
        wh.close();
        const std::vector<std::string> wantClose = {"uirestore " + key};
        check("wallpaper: a mod's close gives back the wallpaper it holds, once", wg.did == wantClose, wg.did.empty() ? "none" : wg.did[0]);
    }
    {
        WallGame wg;
        wg.old = true;
        lh::Host wh(wg);
        wh.loadAll(g_root + L"\\wall");
        check("wallpaper: a ViceHook without the export gives nil and \"needs a newer ViceHook\"", wg.noted("wall a nil needs a newer ViceHook|false false|nil"), wg.notes.empty() ? "" : wg.notes[0]);
    }

    // ---- picture swaps (W12): a dictionary loads, sprites by name or hash, the same swap twice is one entry, a mod gives
    // back only its own and only while it swapped last, no argument gives back all of its own, a close gives back the rest
    struct PicGame : FakeGame {
        std::vector<std::string> did;
        int pictureDictionaryLoad(const std::string& d) override { return d == "gone" ? -1 : d == "slow" ? 0 : 1; }
        int64_t mapSpriteAdd(const std::string& d, const std::string& t) override { return did.push_back("add " + d + " " + t), t == "white" ? 777 : 0; }
        int mapSpriteSwap(uint32_t s, const std::string& d, const std::string& t) override {
            return did.push_back("swap " + std::to_string(s) + " " + d + " " + t), 1;
        }
        void mapSpriteRestore(uint32_t s) override { did.push_back("restore " + std::to_string(s)); }
        int uiPictureSwap(uint64_t k, const std::string& d, const std::string& t) override {
            return did.push_back("ui " + std::to_string(k) + " " + d + " " + t), 1;
        }
        void uiPictureRestore(uint64_t k) override { did.push_back("uirestore " + std::to_string(k)); }
    };
    CreateDirectoryW((g_root + L"\\pics").c_str(), nullptr);
    CreateDirectoryW((g_root + L"\\pics\\a").c_str(), nullptr);
    CreateDirectoryW((g_root + L"\\pics\\b").c_str(), nullptr);
    CreateDirectoryW((g_root + L"\\pics\\c").c_str(), nullptr);
    put(L"pics\\a\\main.lua", R"(
local d1, d2, w2 = vh.picture_dictionary("vh"), vh.picture_dictionary("slow")
local d3, w3 = vh.picture_dictionary("gone")
vh.notify(string.format("pic dict %s %s %s %s", tostring(d1), tostring(d2), tostring(d3), w3))
local s = vh.map_sprite("vh", "white")
local none, why = vh.map_sprite("vh", "nothing")
vh.notify(string.format("pic add %s %s %s", tostring(s), tostring(none), why))
vh.map_sprite_swap(1001, "vh", "white")
vh.map_sprite_swap(1001, "vh", "white")
vh.map_sprite_swap("blip_x", "vh", "white")
vh.notify("pic hash " .. vh.joaat("blip_x"))
vh.ui_picture_swap("app_icon_default", "vh", "magenta")
vh.map_sprite_swap(3333, "vh", "white")
vh.notify(string.format("pic errors %s %s %s %s", tostring(pcall(vh.map_sprite_swap, 1.5, "vh", "white")), tostring(pcall(vh.map_sprite_swap, 0, "vh", "white")),
  tostring(pcall(vh.ui_picture_swap, 2.5, "vh", "white")), tostring(pcall(vh.map_sprite_restore, {}))))
local done = false
vh.on_frame(function()
  if not done then done = true vh.notify("pic a restores 3333 " .. tostring(vh.map_sprite_restore(3333))) end
end)
)");
    put(L"pics\\b\\main.lua", R"(
vh.map_sprite_swap(3333, "vh", "white")
vh.notify("pic b restores a's 1001 " .. tostring(vh.map_sprite_restore(1001)))
vh.map_sprite_swap(2002, "vh", "white")
vh.ui_picture_swap(77, "vh", "x")
)");
    put(L"pics\\c\\main.lua", R"(
vh.map_sprite_swap(4001, "vh", "white")
vh.map_sprite_swap(4002, "vh", "white")
vh.ui_picture_swap(88, "vh", "x")
vh.notify(string.format("pic c all %s %s", tostring(vh.map_sprite_restore()), tostring(vh.map_sprite_restore())))
)");
    {
        PicGame pg;
        lh::Host ph(pg);
        ph.loadAll(g_root + L"\\pics");
        std::string h;
        for (auto& n : pg.notes)
            if (n.rfind("pic hash ", 0) == 0) h = n.substr(9);
        check("pictures: a dictionary loads (true), still loading and gone give nil and the reason; a sprite is made, or nil and why",
              pg.noted("pic dict true nil nil no such dictionary") && pg.noted("pic add 777 nil the dictionary isn't loaded yet, or has no such picture"),
              pg.notes.empty() ? "" : pg.notes[0]);
        check("pictures: a float or 0 for a sprite or key, and a table, are errors", pg.noted("pic errors false false false false"));
        const std::string key = std::to_string(0x7F76BAFA77B67264ull);  // name64("app_icon_default"), the key W12's part swaps
        const std::vector<std::string> want = {"add vh white", "add vh nothing", "swap 1001 vh white", "swap 1001 vh white", "swap " + h + " vh white",
                                               "ui " + key + " vh magenta", "swap 3333 vh white", "swap 3333 vh white", "swap 2002 vh white",
                                               "ui 77 vh x", "swap 4001 vh white", "swap 4002 vh white", "ui 88 vh x", "restore 4001", "restore 4002"};
        check("pictures: what reaches the game (a name hashed, a UI picture's name as its name64, the same swap twice is sent twice)",
              pg.did == want, [&] { std::string t; for (auto& x : pg.did) t += x + "; "; return t; }());
        check("pictures: a mod's restore of a sprite it didn't swap, or that another mod swapped since, says false and leaves the game alone",
              pg.noted("pic b restores a's 1001 false"));
        pg.did.clear();
        pg.now += 16, ph.frame();
        check("pictures: restoring the sprite another mod took over since says false, and nothing reaches the game",
              pg.noted("pic a restores 3333 false") && pg.did.empty());
        check("pictures: a restore with no argument gives back all of the mod's own map sprites (then false), and not its UI pictures",
              pg.noted("pic c all true false"));
        pg.did.clear();
        ph.close();
        const std::vector<std::string> closing = {"restore 777", "restore 1001", "restore " + h, "uirestore " + key,
                                                   "restore 3333", "restore 2002", "uirestore 77", "uirestore 88"};
        check("pictures: a close gives back what each mod still holds, once each, the map sprites it added too",
              pg.did == closing, [&] { std::string t; for (auto& x : pg.did) t += x + "; "; return t; }());
    }

    // ---- shop lists (W4): read, add, remove; a mod undoes only the pairs it changed, and only while still as it left them
    struct ShopGame : FakeGame {
        std::vector<uint32_t> gun = {0x10, 0x200, 0x11, 0x200};  // the gun counter's stock pairs
        std::vector<std::string> did;
        int shopItems(uint32_t shop, std::vector<uint32_t>* out) override { return shop == 0x15812A9Bu ? (*out = gun, int(gun.size() / 2)) : -1; }
        bool shopAdd(uint32_t shop, uint32_t item, uint32_t cat) override {
            if (shop != 0x15812A9Bu) return false;
            did.push_back("add " + std::to_string(item) + " " + std::to_string(cat));
            return gun.push_back(item), gun.push_back(cat), true;
        }
        bool shopRemove(uint32_t shop, uint32_t item, uint32_t cat) override {
            if (shop != 0x15812A9Bu) return false;
            did.push_back("remove " + std::to_string(item) + " " + std::to_string(cat));
            bool any = false;
            for (size_t i = 0; i + 1 < gun.size();)
                if (gun[i] == item && (!cat || gun[i + 1] == cat)) gun.erase(gun.begin() + i, gun.begin() + i + 2), any = true;
                else i += 2;
            return any;
        }
        bool has(uint32_t item, uint32_t cat) const {
            for (size_t i = 0; i + 1 < gun.size(); i += 2)
                if (gun[i] == item && gun[i + 1] == cat) return true;
            return false;
        }
    };
    CreateDirectoryW((g_root + L"\\shops").c_str(), nullptr);
    put(L"shops\\s\\main.lua", R"(
local G = 0x15812A9B
local before = #vh.shop_items(G)
vh.notify(string.format("shop %d %s %s %s %s %s %s %d", before, tostring(vh.shop_item_add(G, 0x100, 0x200)),
  tostring(vh.shop_item_add(G, 0x10, 0x200)), tostring(vh.shop_item_remove(G, 0x10)), tostring(vh.shop_item_remove(G, 0x999)),
  tostring(vh.shop_items(1)), tostring(vh.shop_item_add(1, 1, 1)), #vh.shop_items(G)))
)");
    {
        ShopGame sg;
        lh::Host sh(sg);
        sh.loadAll(g_root + L"\\shops");
        check("shops: read a list, add (one already there says true), remove under any category, false for one not there, nil for no such shop",
              sg.noted("shop 2 true true true false nil false 2"), sg.notes.empty() ? "" : sg.notes[0]);
        check("shops: the adds and removes reach the game (no add for a pair already there; a remove with no category is 0)",
              sg.did == std::vector<std::string>{"add 256 512", "remove 16 0"} && sg.has(0x100, 0x200) && !sg.has(0x10, 0x200),
              [&] { std::string t; for (auto& x : sg.did) t += x + "; "; return t; }());
        sg.did.clear();
        sh.loadAll(g_root + L"\\shops");  // reload: undo first, then the mod runs again
        check("shops: a reload undoes the mod's own changes, newest first (its removal put back, its add removed)",
              sg.did.size() >= 2 && sg.did[0] == "add 16 512" && sg.did[1] == "remove 256 512", sg.did.empty() ? "" : sg.did[0]);
        sg.gun = {0x11, 0x200, 0x10, 0x200};  // another mod puts back the pair this one took out, and takes out the one it added
        sg.did.clear();
        sh.loadAll(g_root + L"\\shops");
        check("shops: a pair another mod changed since is left alone on reload",
              !sg.did.empty() && sg.did[0] == "add 256 512", sg.did.empty() ? "" : sg.did[0]);
    }

    // ---- the loader's loose streamed files (W15): by type, a page at a time, nil without the loader's list
    struct StreamGame : FakeGame {
        bool loader = true;
        int streamFiles(uint32_t type, VhStreamFile* out, int cap) override {
            if (!loader) return -1;
            static const VhStreamFile all[] = {{"vh_dance.zcd", 0x11, 67, 0x1111, 0, 2}, {"walk.zcd", 0x22, 67, 0x2222, 1, 1},
                                               {"car.yft", 0x33, 5, 0x3333, 2, 2}};
            int n = 0;
            for (auto& f : all)
                if (!type || f.type == type) {
                    if (n < cap) out[n] = f;
                    n++;
                }
            return n;
        }
    };
    CreateDirectoryW((g_root + L"\\stream").c_str(), nullptr);
    put(L"stream\\s\\main.lua", R"(
local all, n = vh.stream_files()
if not all then vh.notify("stream nil " .. tostring(n)) return end
local clips, cn = vh.stream_files("clip_dictionary")
local page, pn = vh.stream_files(nil, 2, 1)
vh.notify(string.format("stream %d %d %d %d %s %s %s %s %s %d|%s %s", #all, n, #clips, cn, clips[1].name, tostring(clips[1].added),
  tostring(clips[2].replaced), tostring(clips[2].added), page[1].name, pn, tostring(pcall(vh.stream_files, nil, 1, 257)),
  tostring(pcall(vh.stream_files, "nope"))))
)");
    {
        StreamGame stg;
        lh::Host sth(stg);
        sth.loadAll(g_root + L"\\stream");
        check("stream files: every type and clip dictionaries, replaced and added, a page of one, count over 256 and a bad type are errors",
              stg.noted("stream 3 3 2 2 vh_dance.zcd true true false walk.zcd 3|false false"), stg.notes.empty() ? "" : stg.notes[0]);
        StreamGame none;
        none.loader = false;
        lh::Host nh(none);
        nh.loadAll(g_root + L"\\stream");
        check("stream files: nil without the loader's list", none.noted("stream nil nil"), none.notes.empty() ? "" : none.notes[0]);
    }

    // ---- the game atlas (W13): making, failed, ready with its fonts and icons; glyphs by character or code; image_part
    struct AtlasGame : FakeGame {
        int state = 0;
        std::vector<std::string> parts;
        int atlas(int* t, int* w, int* h, float* em) override { return state == 1 && (*t = 7, *w = 2048, *h = 1024, *em = 32), state; }
        std::string atlasError() override { return "no vicerpf.exe"; }
        bool atlasFont(int i, std::string* n, float* a, float* d) override { return i == 0 && (*n = "pricedown", *a = 28, *d = 6, true); }
        bool atlasIconName(int i, std::string* n) override { return i < 2 && (*n = "Main_Button_" + std::to_string(i + 1), true); }
        bool atlasGlyph(const std::string& f, uint32_t c, VhAtlasPlace* p) override {
            return f == "pricedown" && (c == 65 || c == 233) && (*p = VhAtlasPlace{int(c), 2, 24, 30, 1.5f, 26, 22}, true);
        }
        bool atlasIcon(const std::string& n, VhAtlasPlace* p) override { return n == "Main_Button_2" && (*p = VhAtlasPlace{100, 0, 40, 40, 0, 0, 40}, true); }
        bool imageSize(int t, int* w, int* h) override { return (t == 7 && (*w = 2048, *h = 1024, true)) || (t == 21 && (*w = 1024, *h = 512, true)); }
        void drawImagePart(int t, float sx, float sy, float sw, float sh, float x, float, float, float, float) override {
            char b[96];
            snprintf(b, sizeof(b), "%d %g %g %g %g %g", t, sx, sy, sw, sh, x);
            parts.push_back(b);
        }
        // W16: em 77 is still being made, font "nope" failed; a glyph's x is the em it was asked at, y 1 every font, 2 alone
        int atlasAt(const std::string& f, float em, int* t, int* w, int* h) override {
            if (em == 77) return 0;
            if (f == "nope") return -1;
            return *t = f.empty() ? 8 : 9, *w = int(em) * 10, *h = int(em) * 5, 1;
        }
        std::string atlasAtError(const std::string& f, float) override { return "no font " + f; }
        bool atlasAtGlyph(const std::string& af, float em, const std::string& f, uint32_t c, VhAtlasPlace* p) override {
            return f == "pricedown" && c == 65 && (*p = VhAtlasPlace{int(em), af.empty() ? 1 : 2, 10, 10, 0, 0, 9}, true);
        }
        bool atlasAtIcon(float em, const std::string& n, VhAtlasPlace* p) override {
            return n == "Main_Button_2" && (*p = VhAtlasPlace{1000 + int(em), 0, 40, 40, 0, 0, 40}, true);
        }
        // W17: a font alone is 48 px with a reach of 6, every font 32 with 4; "making" for font "slow"; a glyph's x is 500 + the reach
        int atlasSdf(const std::string& f, int* t, int* w, int* h, float* em, float* spread) override {
            if (f == "slow") return 0;
            if (f == "nope") return -1;
            *t = f.empty() ? 20 : 21, *w = 1024, *h = 512, *em = f.empty() ? 32.f : 48.f, *spread = f.empty() ? 4.f : 6.f;
            return 1;
        }
        std::string atlasSdfError(const std::string& f) override { return "no sdf " + f; }
        bool atlasSdfGlyph(const std::string& af, const std::string& f, uint32_t c, VhAtlasPlace* p) override {
            return f == "pricedown" && c == 65 && (*p = VhAtlasPlace{500 + (af.empty() ? 4 : 6), 0, 20, 20, 0, 0, 9}, true);
        }
        void drawImagePartSdf(int t, float sx, float sy, float sw, float sh, float x, float, float w, float, uint32_t rgba, float spread) override {
            char b[120];
            snprintf(b, sizeof(b), "sdf %d %g %g %g %g %g %g %08X %g", t, sx, sy, sw, sh, x, w, rgba, spread);
            parts.push_back(b);
        }
        // B28: styles kept as given (their number their place); the draws noted
        std::vector<VhTextStyle> styles;
        int textStyle(const VhTextStyle& st) override { return styles.push_back(st), int(styles.size() - 1); }
        // B32: entity tags; entity .a 99 doesn't exist
        std::vector<std::pair<uint64_t, std::string>> tags;
        int entityOwnerSet(Entity e, const std::string& owner) override {
            if (e.a == 99) return 0;
            const auto it = std::find_if(tags.begin(), tags.end(), [&](auto& t) { return t.first == e.a; });
            if (owner.empty()) return it == tags.end() ? 0 : (tags.erase(it), 1);
            if (it != tags.end()) it->second = owner;
            else tags.push_back({e.a, owner});
            return 1;
        }
        std::string entityOwnerGet(Entity e) override {
            for (auto& t : tags)
                if (t.first == e.a) return t.second;
            return "";
        }
        std::vector<Entity> entitiesOwnedBy(const std::string& owner) override {
            std::vector<Entity> out;
            for (auto& t : tags)
                if (owner.empty() || t.second == owner) out.push_back(Entity{t.first, 0});
            return out;
        }
        // B30: input owners, the last pushed on top
        std::vector<int> owners;
        int nextOwner = 1;
        int inputOwnerPush(const std::string& name, uint32_t block) override {
            parts.push_back("owner " + name + " " + std::to_string(block));
            return owners.push_back(nextOwner), nextOwner++;
        }
        bool inputOwnerPop(int id) override {
            const auto it = std::find(owners.begin(), owners.end(), id);
            if (it == owners.end()) return false;
            owners.erase(it);
            parts.push_back("pop " + std::to_string(id));
            return true;
        }
        bool inputOwnerIsTop(int id) override { return !owners.empty() && owners.back() == id; }
        // B29: layers numbered from 1; begin, end, draw and free noted
        int nextLayer = 1, recording = 0;
        int layerBegin(int l) override {
            if (recording) return -1;
            recording = l ? l : nextLayer++;
            parts.push_back("begin " + std::to_string(recording));
            return recording;
        }
        void layerEnd() override { parts.push_back("end " + std::to_string(recording)), recording = 0; }
        void layerDraw(int l, float dx, float dy) override {
            char b[80];
            snprintf(b, sizeof(b), "layer %d %g %g", l, dx, dy);
            parts.push_back(b);
        }
        void layerFree(int l) override { parts.push_back("free " + std::to_string(l)); }
        void drawBlur(float x, float y, float w, float h, float s, uint32_t tint) override {
            char b[100];
            snprintf(b, sizeof(b), "blur %g %g %g %g %g %08X", x, y, w, h, s, tint);
            parts.push_back(b);
        }
        bool drawGradient(float x, float y, float w, float h, uint32_t from, uint32_t to, int across, float r, float line) override {
            char b[120];
            snprintf(b, sizeof(b), "grad %g %g %g %g %08X %08X %d %g %g", x, y, w, h, from, to, across, r, line);
            parts.push_back(b);
            return true;
        }
        bool clipBegin(float x, float y, float w, float h) override {
            char b[80];
            snprintf(b, sizeof(b), "clip %g %g %g %g", x, y, w, h);
            parts.push_back(b);
            return true;
        }
        void clipEnd() override { parts.push_back("clipend"); }
        void drawTextStyled(const std::string& t, float x, float y, float w, float h, int style) override {
            char b[160];
            snprintf(b, sizeof(b), "styled %s %g %g %g %g %d", t.c_str(), x, y, w, h, style);
            parts.push_back(b);
        }
        void drawGameText(const std::string& f, const std::string& t, float x, float y, float w, float h, int style) override {
            char b[160];
            snprintf(b, sizeof(b), "game %s %s %g %g %g %g %d", f.c_str(), t.c_str(), x, y, w, h, style);
            parts.push_back(b);
        }
    };
    CreateDirectoryW((g_root + L"\\tags").c_str(), nullptr);
    put(L"tags\\a\\main.lua", R"(
local function ent(n) local b = vh.buffer(16) b:set_i64(0, n) return b:entity(0) end
local car, ped, gone = ent(5), ent(6), ent(99)
local s1, s2, s3 = vh.entity_owner(car, "Patrol"), vh.entity_owner(ped, "Garage"), vh.entity_owner(gone, "Patrol")
vh.notify(string.format("tags %s %s %s %s %s %s", tostring(s1), tostring(s2), tostring(s3), tostring(vh.entity_owner(car)),
  tostring(vh.entity_owner(gone)), tostring(pcall(vh.entity_owner, car, string.rep("x", 65)))))
vh.notify(string.format("owned %d %d %d", #vh.entities_owned("Patrol"), #vh.entities_owned(), #vh.entities_owned("nobody")))
vh.entity_owner(car, "")
vh.notify("untagged " .. tostring(vh.entity_owner(car)) .. " " .. #vh.entities_owned())
)");
    CreateDirectoryW((g_root + L"\\owners").c_str(), nullptr);
    put(L"owners\\a\\main.lua", R"(
presses = 0
owner = vh.input_owner("Window A", "keyboard,pad")
vh.on_key(function(k, down) if down and k == "K" then presses = presses + 1 end end)
vh.on_frame(function() vh.notify(string.format("a %d %s %s", presses, tostring(vh.key_down("K")), tostring(vh.input_is_top(owner)))) end)
vh.on("owners.close", function() vh.notify("a closed " .. tostring(vh.input_owner_close(owner)) .. " " .. tostring(vh.input_owner_close(owner))) end)
)");
    put(L"owners\\b\\main.lua", R"(
presses = 0
vh.on("owners.open", function() owner = vh.input_owner("Window B") end)
vh.on("owners.shut", function() vh.input_owner_close(owner) end)
vh.on_key(function(k, down) if down and k == "K" then presses = presses + 1 end end)
vh.on_frame(function() vh.notify(string.format("b %d %s", presses, tostring(vh.key_down("K")))) end)
vh.notify(string.format("b errors %s %s", tostring(pcall(vh.input_owner, "x", "screen")), tostring(vh.input_owner_close(1))))
)");
    CreateDirectoryW((g_root + L"\\layers").c_str(), nullptr);
    put(L"layers\\a\\main.lua", R"(
local a = vh.layer_begin()
vh.layer_end()
local b = vh.layer_begin()
vh.notify(string.format("layers %d %d %s %s %s", a, b, tostring(vh.layer_free(99)), tostring(pcall(vh.layer_begin, 99)), tostring(vh.layer_free(a))))
error("stops while recording")
)");
    put(L"layers\\b\\main.lua", R"(
local l = vh.layer_begin()
vh.draw.rect(0, 0, 0.1, 0.1, 0xFFFFFFFF)
vh.layer_end()
vh.on_frame(function()
  vh.draw.layer(l, 0.1, 0.2)
  vh.draw.layer(42, 0, 0)
  vh.draw.blur(0.1, 0.2, 0.3, 0.4, 0.01, 0x00000080)
  vh.draw.blur(0.1, 0.2, 0.3, 0.4, 0.01)
  vh.draw.gradient(0.1, 0.2, 0.3, 0.4, 0xFF0000FF, 0x0000FFFF, true, 0.01, 0.002)
  vh.draw.gradient(0.1, 0.2, 0.3, 0.4, 0xFF0000FF, 0x0000FFFF)
  vh.draw.clip()
  vh.draw.clip(0.1, 0.1, 0.5, 0.5)
  vh.draw.clip(0.2, 0.2, 0.1, 0.1)
  vh.draw.clip()
end)
)");
    CreateDirectoryW((g_root + L"\\textstyle").c_str(), nullptr);
    put(L"textstyle\\a\\main.lua", R"(
local a = vh.text_style{size = 0.05, color = 0xFFFFFFFF, gradient = 0xFF0000FF, outline = 0.004, outline_color = 0x000000FF,
  shadow_x = 0.002, shadow_y = 0.003, shadow_blur = 0.001, shadow_color = 0x00000080, tracking = 0.1, kerning = false,
  align = 1, fit = "shrink", line_spacing = 1.5, font = 2}
local b = vh.text_style{}
vh.notify(string.format("textstyle %d %d %s %s %s %s", a, b, tostring(pcall(vh.text_style, {colour = 1})),
  tostring(pcall(vh.text_style, {fit = "squash"})), tostring(pcall(vh.text_style, {align = 3})), tostring(pcall(vh.text_style, {font = 9}))))
vh.on_frame(function()
  vh.draw.text_styled("Hello", 0.1, 0.2, 0.3, 0.4, a)
  vh.draw.game_text("pricedown", "VICE", 0.5, 0.5, 0, 0, b)
end)
)");
    CreateDirectoryW((g_root + L"\\atlas").c_str(), nullptr);
    put(L"atlas\\a\\main.lua", R"(
local a, why = vh.game_atlas()
if not a then vh.notify("atlas nil " .. tostring(why)) return end
local g, e, c, i = vh.game_atlas_glyph("pricedown", "A"), vh.game_atlas_glyph("pricedown", "\u{e9}"), vh.game_atlas_glyph("pricedown", 65.0),
  vh.game_atlas_icon("Main_Button_2")
vh.notify(string.format("atlas edge %s %s", tostring(vh.game_atlas_glyph("pricedown", "\x80A")), tostring(pcall(vh.game_atlas_glyph, "pricedown", 65.5))))
vh.notify(string.format("atlas %d %d %d %g %s %d %s %d|%d %g %g %d %d %s %d %s", a.texture, a.width, a.height, a.em, a.fonts[1].name,
  #a.icons, a.icons[2], g.x, e.x, g.origin_x, g.advance, c.x, i.x, tostring(vh.game_atlas_glyph("pricedown", "Z")),
  #a.fonts, tostring(vh.game_atlas_icon("nope"))))
vh.on_frame(function()
  vh.draw.image_part(a.texture, g.x, g.y, g.w, g.h, 10, 10, 24, 30)
  vh.draw.image_part(a.texture, 2040, -5, 30, 20, 20, 10, 24, 30)
  vh.draw.image_part(a.texture, 5, 5, 0, 10, 30, 10, 24, 30)
  vh.draw.image_part(a.texture, 0 / 0, 5, 10, 10, 40, 10, 24, 30)
  vh.draw.image_part(99, 5, 5, 0 / 0, 10, 50, 10, 24, 30)
end)
)");
    CreateDirectoryW((g_root + L"\\atlasat").c_str(), nullptr);
    put(L"atlasat\\a\\main.lua", R"(
local big, all, d = vh.game_atlas("pricedown", 180), vh.game_atlas(nil, 64), vh.game_atlas()
local function x(p) return p and p.x .. "/" .. p.y or "nil" end
vh.notify(string.format("atlasat %s %d %d %d %g %g %d %d|%s %s %s|%s %s %s", big.font, big.size, big.texture, big.width, big.em,
  big.fonts[1].ascent, #big.icons, #all.icons, x(vh.game_atlas_glyph("pricedown", "A", big)), x(vh.game_atlas_glyph("pricedown", "A", all)),
  x(vh.game_atlas_glyph("pricedown", "A", d)), x(vh.game_atlas_icon("Main_Button_2", all)), x(vh.game_atlas_icon("Main_Button_2", big)),
  x(vh.game_atlas_icon("Main_Button_2", d))))
local m1, m2 = vh.game_atlas("pricedown", 77)
local f1, f2 = vh.game_atlas("nope", 64)
vh.notify(string.format("atlasat states %s %s %s %s", tostring(m1), m2, tostring(f1), f2))
vh.notify(string.format("atlasat errors %s %s %s %s %s %s", tostring(pcall(vh.game_atlas, "pricedown", 600)), tostring(pcall(vh.game_atlas, "pricedown", 64.5)),
  tostring(pcall(vh.game_atlas, "pricedown")), tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 9, font = "pricedown"})), tostring(pcall(vh.game_atlas_icon, "x", 5))))
)");
    CreateDirectoryW((g_root + L"\\atlassdf").c_str(), nullptr);
    put(L"atlassdf\\a\\main.lua", R"(
local all, one = vh.game_atlas_sdf(), vh.game_atlas_sdf("pricedown")
local sized = vh.game_atlas(nil, 64)
local function x(p) return p and p.x or "nil" end
vh.notify(string.format("atlassdf %s %g %g %d %s|%s %g %g %d|%s %s %s %s", tostring(all.sdf), all.em, all.spread, all.texture, all.font == "",
  one.font, one.em, one.spread, one.texture, x(vh.game_atlas_glyph("pricedown", "A", all)), x(vh.game_atlas_glyph("pricedown", "A", one)),
  x(vh.game_atlas_glyph("pricedown", "A", sized)), x(vh.game_atlas_icon("Main_Button_2", one))))
local slow, why = vh.game_atlas_sdf("slow")
local bad, why2 = vh.game_atlas_sdf("nope")
vh.notify(string.format("atlassdf states %s %s %s %s", tostring(slow), why, tostring(bad), why2))
vh.notify(string.format("atlassdf errors %s %s %s %s %s %s", tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 21, sdf = true})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 21, sdf = true, font = "pricedown", size = 48})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 21, font = "pricedown", size = 48, sdf = false})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 21, font = "pricedown", size = 48, sdf = 5})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 8, font = "pricedown", size = 100000})),
  tostring(pcall(vh.game_atlas_glyph, "pricedown", "A", {texture = 8, font = "pricedown", size = 0}))))
vh.on_frame(function()
  vh.draw.image_part_sdf(21, 5, 6, 20, 20, 0.1, 0.2, 0.3, 0.1, 0xFF8800FF, one.spread)
  vh.draw.image_part_sdf(21, 5, 6, 0, 20, 0.2, 0.2, 0.3, 0.1, 0xFF8800FF, 6)
  vh.draw.image_part_sdf(21, 0 / 0, 6, 20, 20, 0.3, 0.2, 0.3, 0.1, 0xFF8800FF, 6)
  vh.draw.image_part_sdf(21, 5, 6, 20, 20, 0.4, 0.2, 0, 0.1, 0xFF8800FF, 6)
  vh.draw.image_part_sdf(21, 5, 6, 20, 20, 0.5, 0.2, 0.3, 0.1, 0xFF8800FF, 0 / 0)
  vh.draw.image_part_sdf(21, 5, 6, 20, 20, 0.6, 0.2, 0.3, 0.1, 0xFF8800FF, 500)
  vh.draw.image_part_sdf(21, 1020, 508, 30, 30, 0.7, 0.2, 0.3, 0.1, 0xFF8800FF, 6)
end)
)");
    {
        AtlasGame sd;
        sd.state = 1;
        lh::Host sh(sd);
        sh.loadAll(g_root + L"\\atlassdf");
        sd.now += 16, sh.frame();
        check("atlas sdf: every font at 32 px with a reach of 4, one font alone at 48 with 6, each marked sdf; a glyph is read in the "
              "SDF atlas its table names, and a sized or sdf table has no icons for one font alone",
              sd.noted("atlassdf true 32 4 20 true|pricedown 48 6 21|504 506 64 nil"),
              sd.notes.empty() ? "" : sd.notes[0]);
        check("atlas sdf: nil and \"making\" while one is made, nil and the reason when it failed",
              sd.noted("atlassdf states nil making nil no sdf nope"));
        check("atlas sdf: a table with sdf and no font, with sdf and a size, or with sdf false or 5, or a size of 0 or 100000 is an error, not a read",
              sd.noted("atlassdf errors false false false false false false"), sd.notes.size() > 2 ? sd.notes[2] : "");
        check("atlas sdf: vh.draw.image_part_sdf passes the part, colour and reach through, keeps the part in the picture, and draws "
              "nothing for no size, NaN, a zero width or a negative reach; a reach over 64 counts as 64",
              sd.parts == std::vector<std::string>{"sdf 21 5 6 20 20 0.1 0.3 FF8800FF 6", "sdf 21 5 6 20 20 0.6 0.3 FF8800FF 64",
                                                   "sdf 21 1020 508 4 4 0.7 0.3 FF8800FF 6"},
              [&] { std::string t; for (auto& x : sd.parts) t += x + "; "; return t; }());
    }
    {
        AtlasGame tg;
        lh::Host th(tg);
        th.loadAll(g_root + L"\\tags");
        check("entity tags: vh.entity_owner tags and reads; nil for none, false for an entity that's gone, an owner over 64 bytes is an "
              "error; vh.entities_owned by owner or all; \"\" takes a tag off",
              tg.noted("tags true true false Patrol nil false") && tg.noted("owned 1 2 0") && tg.noted("untagged nil 1"),
              [&] { std::string t; for (auto& x : tg.notes) t += x + "; "; return t; }());
    }
    {
        AtlasGame og;
        {
            lh::Host oh(og);
            oh.loadAll(g_root + L"\\owners");
            auto press = [&] { oh.key('K', true, false), og.now += 16, oh.frame(), oh.key('K', false, false), og.now += 16, oh.frame(); };
            press();
            const bool alone = og.noted("a 1 false true") && og.noted("b 1 false") && og.noted("b errors false false");
            oh.event("owners.open", "{}"), og.now += 16, oh.frame();
            og.notes.clear();
            oh.key('K', true, false), og.now += 16, oh.frame();
            const bool under = og.noted("a 1 false false") && og.noted("b 2 true");
            oh.key('K', false, false), og.now += 16, oh.frame();
            oh.event("owners.shut", "{}"), og.now += 16, oh.frame();
            og.notes.clear();
            press();
            const bool back = og.noted("a 2 false true") && og.noted("b 3 false");
            check("input owners: with Window B over Window A, only B gets the press (on_key and key_down); a mod with no owner left "
                  "gets it too; B closing hands input back to A; a bad block is an error, closing another's owner false",
                  alone && under && back && og.parts.size() >= 3 && og.parts[0] == "owner Window A 3" && og.parts[1] == "owner Window B 0",
                  [&] { std::string t; for (auto& x : og.notes) t += x + "; "; for (auto& x : og.parts) t += x + "; "; return t; }());
            oh.event("owners.close", "{}"), og.now += 16, oh.frame();
            check("input owners: vh.input_owner_close takes the mod's own out once", og.noted("a closed true false"));
        }
    }
    {
        AtlasGame lg;
        {
            lh::Host lhost(lg);
            lhost.loadAll(g_root + L"\\layers");
            lg.now += 16, lhost.frame();
            check("layers: vh.layer_begin makes one, vh.layer_free only the mod's own, recording another's is an error",
                  lg.noted("layers 1 2 false false true"), lg.notes.empty() ? "" : lg.notes[0]);
            const auto has = [&](const char* p) { return std::find(lg.parts.begin(), lg.parts.end(), p) != lg.parts.end(); };
            check("layers: a mod that fails while recording has its recording ended; vh.draw.layer of a layer not its own draws nothing; "
                  "vh.draw.blur passes the rectangle, strength and tint (none: 0)",
                  has("end 2") && has("layer 3 0.1 0.2") && !has("layer 42 0 0") && has("blur 0.1 0.2 0.3 0.4 0.01 00000080") &&
                      has("blur 0.1 0.2 0.3 0.4 0.01 00000000"),
                  [&] { std::string t; for (auto& x : lg.parts) t += x + "; "; return t; }());
            check("B36: vh.draw.gradient passes both colours, across, radius and line (none: 0); vh.draw.clip nests on clipBegin, "
                  "a vh.draw.clip() with none open does nothing, and one left open is ended when the function returns",
                  has("grad 0.1 0.2 0.3 0.4 FF0000FF 0000FFFF 1 0.01 0.002") && has("grad 0.1 0.2 0.3 0.4 FF0000FF 0000FFFF 0 0 0") &&
                      has("clip 0.1 0.1 0.5 0.5") && has("clip 0.2 0.2 0.1 0.1") &&
                      std::count(lg.parts.begin(), lg.parts.end(), "clipend") == 2,
                  [&] { std::string t; for (auto& x : lg.parts) t += x + "; "; return t; }());
            lg.parts.clear();
        }
        check("layers: a mod's layers are freed when it closes", std::find(lg.parts.begin(), lg.parts.end(), "free 3") != lg.parts.end(),
              [&] { std::string t; for (auto& x : lg.parts) t += x + "; "; return t; }());
    }
    {
        AtlasGame ts;
        lh::Host th(ts);
        th.loadAll(g_root + L"\\textstyle");
        ts.now += 16, th.frame();
        const VhTextStyle* a = ts.styles.empty() ? nullptr : &ts.styles[0];
        check("text style: each field by its name; the defaults are white at 0.025; an unknown field, fit, align or font is an error",
              ts.noted("textstyle 0 1 false false false false") && ts.styles.size() == 2 && a->size == sizeof(VhTextStyle) &&
                  a->textSize == 0.05f && a->rgba == 0xFFFFFFFF && a->rgbaBottom == 0xFF0000FF && a->outline == 0.004f &&
                  a->outlineRgba == 0x000000FF && a->shadowX == 0.002f && a->shadowY == 0.003f && a->shadowBlur == 0.001f &&
                  a->shadowRgba == 0x00000080 && a->tracking == 0.1f && a->noKerning == 1 && a->align == 1 &&
                  a->fit == VH_TEXT_SHRINK && a->lineSpacing == 1.5f && a->font == 2 && ts.styles[1].textSize == 0.025f &&
                  ts.styles[1].rgba == 0xFFFFFFFF && ts.styles[1].noKerning == 0,
              ts.notes.empty() ? "" : ts.notes[0]);
        check("text style: vh.draw.text_styled and vh.draw.game_text pass the text, box and style through",
              ts.parts == std::vector<std::string>{"styled Hello 0.1 0.2 0.3 0.4 0", "game pricedown VICE 0.5 0.5 0 0 1"},
              [&] { std::string t; for (auto& x : ts.parts) t += x + "; "; return t; }());
    }
    {
        AtlasGame at;
        at.state = 1;
        lh::Host ah(at);
        ah.loadAll(g_root + L"\\atlasat");
        check("atlas sizes: pricedown alone at 180 px and every font at 64; font and size in the table, ascent scaled, icons only "
              "with every font; glyphs and icons read in the atlas the table names (the default one too)",
              at.noted("atlasat pricedown 180 9 1800 180 157.5 0 2|180/2 64/1 65/2|1064/0 nil 100/0"), at.notes.empty() ? "" : at.notes[0]);
        check("atlas sizes: nil and \"making\" while one is made, nil and the reason when it failed",
              at.noted("atlasat states nil making nil no font nope"));
        check("atlas sizes: a size outside 8 to 512, a fraction, a font with no size, and a table not from vh.game_atlas are errors",
              at.noted("atlasat errors false false false false false false"));
    }
    {
        AtlasGame making, failed, ready;
        failed.state = -1, ready.state = 1;
        lh::Host mh2(making), fh2(failed), rh(ready);
        mh2.loadAll(g_root + L"\\atlas"), fh2.loadAll(g_root + L"\\atlas"), rh.loadAll(g_root + L"\\atlas");
        check("atlas: nil and \"making\" while it's made, nil and the reason when it failed",
              making.noted("atlas nil making") && failed.noted("atlas nil no vicerpf.exe"));
        check("atlas: the picture, its fonts and icons; a glyph by character (UTF-8 too) or code, an icon, nil for what isn't there",
              ready.noted("atlas 7 2048 1024 32 pricedown 2 Main_Button_2 65|233 1.5 22 65 100 nil 1 nil"), ready.notes.empty() ? "" : ready.notes[0]);
        ready.now += 16, rh.frame();
        check("atlas: a code as a float (65.0) is a code, 65.5 is an error, and a stray UTF-8 continuation byte gives nil",
              ready.noted("atlas edge nil false"));
        check("atlas: vh.draw.image_part draws a glyph, keeps a part inside the picture, and draws nothing for a part of no size or NaN",
              ready.parts == std::vector<std::string>{"7 65 2 24 30 10", "7 2040 0 8 20 20"},
              [&] { std::string t; for (auto& x : ready.parts) t += x + "; "; return t; }());
    }

    // ---- vh.audio (A11): a file from the mod's folder through ViceHook's audioPlay and audioPlayAt, stop, volume
    struct AudioGame : FakeGame {
        std::map<int, float> vol;
        std::map<int, std::wstring> path;
        std::map<int, bool> loop;
        std::map<int, std::string> at;
        std::vector<int> stopped;
        int next = 1;
        int soundPlay(const std::wstring& p, float v, bool l, const Vector3* pos, float range, std::string* why) override {
            if (p.find(L"missing") != std::wstring::npos) return *why = "no such file", 0;
            if (pos) at[next] = std::to_string(int(pos->x)) + " " + std::to_string(int(range));
            return path[next] = p, vol[next] = v, loop[next] = l, next++;
        }
        bool soundStop(int id) override { return stopped.push_back(id), vol.erase(id) > 0; }
        bool soundVolume(int id, float v) override { return vol.count(id) && (vol[id] = v, true); }
        int soundPlaying(int id) override { return vol.count(id) ? 1 : -1; }
    };
    std::wstring auDir = g_root + L"\\audio";
    CreateDirectoryW(auDir.c_str(), nullptr);
    put(L"audio\\a\\main.lua", R"(
A = vh.audio.play("song.mp3", {volume = 0.5, loop = true})
B = vh.audio.play_at("horn.wav", {x = 7, y = 0, z = 0}, 20)
C = vh.audio.play_at("horn.wav", {x = 3, y = 0, z = 0})
local miss, why = vh.audio.play("missing.wav")
vh.notify(string.format("audio %d %d %d %s %s", A, B, C, tostring(miss), why))
vh.notify("audio errors " .. tostring(pcall(vh.audio.play, "..\\x.wav")) .. " " ..
  tostring(pcall(vh.audio.play_at, "horn.wav", {x = 0, y = 0, z = 0}, 0)))
vh.hotkey("F7", function() vh.notify("audio volume " .. tostring(vh.audio.volume(A, 2)) .. " " ..
  tostring(vh.audio.volume(B, 0.25)) .. " " .. tostring(vh.audio.volume(99, 1))) end)
vh.hotkey("F8", function() vh.notify("audio stop " .. tostring(vh.audio.stop(A)) .. " " .. tostring(vh.audio.stop(A))) end)
vh.hotkey("F9", function()
  local n, last = 0, nil
  repeat n = n + 1; last = vh.audio.play("song.mp3") until not last or n > 20
end)
)");
    {
        AudioGame ag;
        lh::Host ah(ag);
        ah.loadAll(auDir);
        check("audio: play and play_at give ids; a file that isn't there gives nil and why", ag.noted("audio 1 2 3 nil no such file"));
        check("audio: the file is the one in the mod's folder, with its volume and loop",
              ag.path[1] == auDir + L"\\a\\song.mp3" && ag.vol[1] == 0.5f && ag.loop[1] && !ag.loop[2] && !ag.at.count(1));
        check("audio: play_at hands ViceHook the place and the range (30 m by default)", ag.at[2] == "7 20" && ag.at[3] == "3 30",
              ag.at[2] + " / " + ag.at[3]);
        check("audio: a path out of the folder and a range of 0 are errors", ag.noted("audio errors false false"));
        ah.hotkey(0x76);  // F7
        check("audio: volume clamps to 1, works on a play_at sound, and is false for another id",
              ag.noted("audio volume true true false") && ag.vol[1] == 1.0f && ag.vol[2] == 0.25f);
        ah.hotkey(0x77);  // F8
        check("audio: stop stops it once", ag.noted("audio stop true false") && ag.stopped == std::vector<int>{1});
        ag.stopped.clear();
        ah.loadAll(auDir);
        check("audio: a mod's sounds stop when it reloads", ag.stopped == std::vector<int>{2, 3});
        ag.stopped.clear();
        ah.hotkey(0x78);  // F9: the mod's 3 sounds and 13 more, then the 17th is an error, which turns the mod off
        check("audio: at most 16 sounds at once per mod", ag.logged("at most 16 sounds at once") && ag.stopped.size() == 16,
              std::to_string(ag.stopped.size()));
    }

    // ---- vh.hud (B11): the game's own HUD through ViceHook's hud* exports
    struct HudGame : FakeGame {
        std::vector<std::string> shown;
        std::vector<std::pair<int, int>> cleared;
        int next = 1;
        int hudShow(int kind, const std::string& title, const std::string& text, float s) override {
            return shown.push_back(std::to_string(kind) + "|" + title + "|" + text + "|" + std::to_string(int(s * 10))), kind == 0 ? 1 : next++;
        }
        void hudClear(int kind, int id) override { cleared.push_back({kind, id}); }
        bool hudPromptPressed(int id) override { return id == 3; }
        std::string hudObjectiveText() override { return "the words"; }
    };
    std::wstring hudDir = g_root + L"\\hud";
    CreateDirectoryW(hudDir.c_str(), nullptr);
    put(L"hud\\h\\main.lua", R"(
local ok = vh.hud.objective("Go to the marker", 10)
local h = vh.hud.hint("Body", "Title")
local s = vh.hud.subtitle("A line", 3)
local p = vh.hud.prompt("Open")
vh.hud.clear(h, "hint")
vh.notify(string.format("hud %s %d %d %d %s %s", tostring(ok), h, s, p, tostring(vh.hud.pressed(p)), vh.hud.objective_text()))
vh.notify("hud errors " .. tostring(pcall(vh.hud.tip, "")) .. " " .. tostring(pcall(vh.hud.toast, "a\nb")) .. " " ..
  tostring(pcall(vh.hud.hint, "x", nil, 61)) .. " " .. tostring(pcall(vh.hud.clear, 1, "nope")))
)");
    {
        HudGame hg2;
        lh::Host hh2(hg2);
        hh2.loadAll(hudDir);
        check("hud: objective, hint, subtitle and prompt reach ViceHook with their texts and times",
              hg2.shown.size() == 4 && hg2.shown[0] == "0||Go to the marker|100" && hg2.shown[1] == "7|Title|Body|80" &&
                  hg2.shown[2] == "100||A line|30" && hg2.shown[3] == "200||Open|0",
              hg2.shown.empty() ? "" : hg2.shown[0] + " / " + hg2.shown.back());
        check("hud: ids come back, pressed and the objective's text are read", hg2.noted("hud true 1 2 3 true the words"));
        check("hud: an empty text, a control character, over 60 s and an unknown kind are errors", hg2.noted("hud errors false false false false"));
        hg2.cleared.clear();
        hh2.loadAll(hudDir);
        check("hud: a mod's prompts are deleted when it reloads", !hg2.cleared.empty() && hg2.cleared[0] == std::make_pair(200, 3));
    }

    // vh.hud.choices: up to 4 prompts on A, B, X and Y (hudPromptFor), the one pressed, and clear
    {
        struct ChoiceGame : HudGame {
            std::vector<std::pair<std::string, uint32_t>> prompts;
            int promptFor(const std::string& text, uint32_t action) override {
                prompts.push_back({text, action});
                return 10 + static_cast<int>(prompts.size());
            }
            bool hudPromptPressed(int id) override { return id == 12; }
        };
        CreateDirectoryW((g_root + L"\\choice").c_str(), nullptr);
        put(L"choice\\c\\main.lua", R"(
local id = vh.hud.choices({"Yes", "No", "Later"}, "Take the job?")
vh.notify("chosen " .. tostring(vh.hud.chosen(id)) .. " " .. tostring(vh.hud.chosen(99)))
vh.notify("too many " .. tostring(pcall(vh.hud.choices, {"a", "b", "c", "d", "e"})))
vh.hud.clear(id, "choices")
vh.notify("after clear " .. tostring(vh.hud.chosen(id)))
)");
        ChoiceGame cg2;
        lh::Host ch2(cg2);
        ch2.loadAll(g_root + L"\\choice");
        check("choices: one prompt per choice, on A, B and X, and the title as a hint",
              cg2.prompts.size() == 3 && cg2.prompts[0] == std::make_pair(std::string("Yes"), 0x5181713Du) &&
                  cg2.prompts[1].second == 0x3B24C470u && cg2.prompts[2].second == 0xE3BF959Bu && cg2.shown.size() == 1 &&
                  cg2.shown[0] == "7||Take the job?|600");
        check("choices: chosen gives the place of the one pressed; five is an error", cg2.noted("chosen 2 nil") && cg2.noted("too many false"));
        int gone = 0;
        for (auto& c : cg2.cleared) gone += (c.first == 200 && c.second >= 11 && c.second <= 13) || c.first == 7;
        check("choices: clear takes its prompts and title down", gone == 4 && cg2.noted("after clear nil"));
    }

    // ---- tools/vh.d.lua (editor stubs) names every vh function the host has, and nothing it hasn't
    std::wstring apiList = g_root + L"\\apilist";
    CreateDirectoryW(apiList.c_str(), nullptr);
    put(L"apilist\\list\\main.lua", R"(
local names = {}
for k, v in pairs(vh) do
  if type(v) == "function" then names[#names + 1] = k
  elseif type(v) == "table" and (k == "draw" or k == "json" or k == "store" or k == "ui" or k == "audio" or k == "hud" or k == "anim" or k == "phone") then
    for k2, v2 in pairs(v) do if type(v2) == "function" then names[#names + 1] = k .. "." .. k2 end end
  end
end
table.sort(names)
vh.notify("api " .. table.concat(names, " "))
)");
    {
        FakeGame lg;
        lh::Host lhst(lg);
        lhst.loadAll(apiList);
        std::string have;
        for (auto& n : lg.notes)
            if (n.rfind("api ", 0) == 0) have = n.substr(4);
        std::string stubs;
        FILE* f = fopen("tools\\vh.d.lua", "rb");
        if (f) {
            char b[65536];
            size_t n;
            while ((n = fread(b, 1, sizeof(b), f)) > 0) stubs.append(b, n);
            fclose(f);
        }
        std::string missing, extra;
        size_t at = 0, count = 0;
        while (at < have.size()) {
            size_t sp = have.find(' ', at);
            std::string name = have.substr(at, sp == std::string::npos ? std::string::npos : sp - at);
            at = sp == std::string::npos ? have.size() : sp + 1;
            count++;
            if (stubs.find("function vh." + name + "(") == std::string::npos) missing += " " + name;
        }
        for (size_t p = stubs.find("\nfunction vh."); p != std::string::npos; p = stubs.find("\nfunction vh.", p + 1)) {
            std::string name = stubs.substr(p + 13, stubs.find('(', p) - p - 13);
            if ((" " + have + " ").find(" " + name + " ") == std::string::npos) extra += " " + name;
        }
        check("tools/vh.d.lua has a stub for each of the host's vh functions, and none it lacks (run from the repo's root)",
              !stubs.empty() && count > 70 && missing.empty() && extra.empty(), "missing:" + missing + " extra:" + extra);
    }

    // ---- time per mod per frame: vh.perf, and a warning once over 5 ms; the memory cap is a setting
    std::wstring perfDir = g_root + L"\\perf";
    CreateDirectoryW(perfDir.c_str(), nullptr);
    put(L"perf\\slow\\main.lua", "vh.on_frame(function() local t = os.clock() while os.clock() - t < 0.007 do end end)\n"
                                 "vh.page('Slow'):action('Perf', function() local a, m = vh.perf() vh.notify(string.format('perf %.1f %.1f', a, m)) end)\n");
    put(L"perf\\quick\\main.lua", "vh.on_frame(function() end)\nvh.page('Quick'):action('Perf', function() local a = vh.perf() vh.notify('quick ' .. (a < 1 and 'fast' or a)) end)\n");
    {
        FakeGame pg;
        lh::Host ph(pg);
        ph.loadAll(perfDir);
        for (int i = 0; i < 60; i++) ph.frame();
        int warned = 0;
        for (auto& n : pg.notes) warned += n.find("Lua mod slow takes") != std::string::npos;
        ph.select(ph.generation(), 0, 0, 0);
        ph.select(ph.generation(), 1, 0, 0);
        std::string perf;
        for (auto& n : pg.notes)
            if (n.rfind("perf ", 0) == 0) perf = n;
        double avg = 0, mx = 0;
        sscanf(perf.c_str(), "perf %lf %lf", &avg, &mx);
        check("perf: a mod over 5 ms a frame is named once, in the log and a notification",
              warned == 1 && pg.logged("Lua mod slow takes"), std::to_string(warned));
        check("perf: vh.perf gives its average and most per frame", avg > 5 && mx >= avg, perf);
        check("perf: a quick mod reads near 0 and is not named", pg.noted("quick fast") && !pg.logged("Lua mod quick takes"));
        ph.setMemoryCap(16u << 20);
        put(L"perf\\quick\\main.lua", "local t = {} for i = 1, 1e6 do t[i] = string.rep('x', 64) .. i end\n");
        ph.loadAll(perfDir);
        check("perf: the memory cap setting turns off a mod over it (16 MB here)",
              !ph.find("quick")->on && ph.find("quick")->error.find("not enough memory") != std::string::npos, ph.find("quick")->error);
    }

    // ---- vh.settings and vh.ui come from menu/vh.lua, built into the host
    std::wstring setDir = g_root + L"\\settings";
    CreateDirectoryW(setDir.c_str(), nullptr);
    put(L"settings\\cfg\\main.lua", R"(
local s = vh.settings({
  {key = "on", label = "On", default = true},
  {key = "level", label = "Level", default = 2, min = 1, max = 3, step = 1},
  {key = "mode", label = "Mode", default = "b", options = {"a", "b"}},
}, function(k, v) vh.notify("changed " .. k .. " " .. tostring(v)) end)
vh.page("Main"):action("Show", function() vh.notify(string.format("values %s %d %s", tostring(s.on), s.level, s.mode)) end)
local ok, why = pcall(vh.settings, {{key = "x", label = "X", default = {}}})
vh.notify("bad " .. tostring(not ok))
vh.notify("ui " .. type(vh.ui.window))
)");
    {
        FakeGame sg;
        lh::Host sh(sg);
        sh.loadAll(setDir);
        lh::Mod* cm = sh.find("cfg");
        const bool page = cm && cm->pages.size() == 2 && cm->pages[0].settings && cm->pages[0].title == "cfg settings" &&
                          cm->pages[0].items.size() == 3 && !cm->pages[1].settings;
        check("settings: vh.settings makes a settings page of three items, a bad default is an error, vh.ui is there",
              page && sg.noted("bad true") && sg.noted("ui function"),
              cm ? std::to_string(cm->pages.size()) + " pages, first " + (cm->pages.empty() ? "" : cm->pages[0].title) + ", " +
                       std::to_string(cm->pages.empty() ? 0 : cm->pages[0].items.size()) + " items; " + cm->error
                 : "no mod");
        *cm->pages[0].items[0].on = false;    // the menu turns the toggle off, then tells the mod
        sh.select(sh.generation(), 0, 0, 0);
        *cm->pages[0].items[2].value = 0;     // the menu moves the choice to "a", then tells the mod
        sh.select(sh.generation(), 0, 0, 2);
        sh.select(sh.generation(), 0, 1, 0);  // Main page: Show
        auto readText = [](const std::wstring& path) {
            std::string t;
            if (FILE* f = _wfopen(path.c_str(), L"rb")) {
                char b[4096];
                size_t n;
                while ((n = fread(b, 1, sizeof(b), f)) > 0) t.append(b, n);
                fclose(f);
            }
            return t;
        };
        check("settings: a change is told, kept in the values and saved in store.json",
              sg.noted("changed on false") && sg.noted("values false 2 a") && readText(setDir + L"\\cfg\\store.json").find("\"mode\":\"a\"") != std::string::npos,
              readText(setDir + L"\\cfg\\store.json"));
    }

    // ---- toward VISE's Luau (L2, work/lua-gap.md): what L2 added
    {
        struct L2Game : FakeGame {
            std::map<int, Vector3> sounds;  // id -> place (x 0: a plain one)
            std::vector<std::string> did;
            int soundPlay(const std::wstring&, float, bool, const Vector3* pos, float, std::string*) override {
                const int id = static_cast<int>(sounds.size()) + 1;
                return sounds[id] = pos ? *pos : Vector3{}, id;
            }
            int soundPlaying(int id) override { return sounds.count(id) ? 1 : -1; }
            bool soundMove(int id, Vector3 at) override { return sounds.count(id) && sounds[id].x != 0 && (sounds[id] = at, true); }
            int padKind() override { return 2; }
            int font(const std::string& what, int weight, bool italic) override {
                return did.push_back("font " + what.substr(what.find_last_of('\\') + 1) + " " + std::to_string(weight) + " " +
                                     (italic ? "i" : "-")), what == "No Such Font" ? -1 : 64;
            }
            int pixels(int tex, const uint32_t* px, int w, int h) override {
                char b[96];
                snprintf(b, sizeof(b), "pixels %d %dx%d %08X", tex, w, h, px[0]);
                return did.push_back(b), tex < 0 ? 77 : tex;
            }
            bool screen(int* w, int* h) override { return *w = 1280, *h = 720, true; }
            void mask(const uint8_t* a, int w, int h) override {
                if (!a) return did.push_back("unmask");
                int on = 0;
                for (int i = 0; i < w * h; i++) on += a[i] == 255;
                did.push_back("mask " + std::to_string(w) + " " + std::to_string(on));
            }
            std::vector<Mission> missions() override { return {{0x8584206E, "Gone Fishing", "int_chase", "Story", 1, 2, true}}; }
            std::map<uint32_t, std::string> labels{{0x1234u, "Settings"}};
            std::map<uint32_t, std::string> set;
            bool labelSet(uint32_t id, const std::string& text) override { return set[id] = text, true; }
            void labelClear(uint32_t id) override { set.erase(id); }
            bool labelGet(uint32_t id, std::string* out) override {
                auto it = set.count(id) ? set.find(id) : labels.find(id);
                return it != labels.end() && (*out = it->second, true);
            }
            bool memRead(uint64_t at, void* out, size_t n) override {
                static const char text[] = "hello\0rest";
                if (at < 0x2000 || at >= 0x2000 + sizeof(text)) return false;
                memset(out, 'x', n);
                memcpy(out, text + (at - 0x2000), std::min(n, sizeof(text) - static_cast<size_t>(at - 0x2000)));
                return true;
            }
        };
        CreateDirectoryW((g_root + L"\\l2").c_str(), nullptr);
        put(L"l2\\a\\main.lua", R"(
local n = vh.notify
vh.exports.hello = function() return 1 end
vh.on_unload(function(why) vh.notify("unload first " .. why) end)
vh.on_unload(function(why) vh.notify("unload last " .. why) end)
n("platform " .. vh.platform())
local s = vh.stats()
n(string.format("stats %d %d %s", s.mods, s.running, tostring(s.memory > 0 and s.memory_cap > 0)))
n("joaat " .. tostring(vh.joaat("ABC", true) ~= vh.joaat("ABC")) .. " " .. tostring(vh.joaat("abc", true) == vh.joaat("ABC")))
n("native_id " .. tostring(vh.native_id("PLAYER::PLAYER_PED_ID") ~= nil) .. " " .. tostring(vh.native_id("NO::SUCH")))
n("mem_string " .. tostring(vh.mem_string(0x2000)) .. " " .. tostring(vh.mem_string(0x10)))
local t1 = vh.after(1000, function() end)
vh.every(500, function() end)
n("cancel_all " .. vh.cancel_all() .. " " .. tostring(vh.cancel(t1)))
vh.store.set("b", 1) vh.store.set("a", 2)
local k = vh.store.keys()
vh.store.clear()
n("store " .. table.concat(k, ",") .. " " .. tostring(vh.store.get("a")) .. " " .. #vh.store.keys())
local plain, at = vh.audio.play("x.wav"), vh.audio.play_at("x.wav", {x = 5, y = 0, z = 0})
n("audio " .. tostring(vh.audio.playing(at)) .. " " .. tostring(vh.audio.move(at, {x = 9, y = 1, z = 2})) .. " " ..
  tostring(vh.audio.move(plain, {x = 1, y = 1, z = 1})) .. " " .. tostring(vh.audio.playing(99)))
n("pad " .. tostring(vh.pad() and vh.pad().kind))
n("font " .. tostring(vh.font("Arial Black", 700, true)) .. " " .. tostring(vh.font("No Such Font")) .. " " ..
  tostring(pcall(vh.font, "..\\x.ttf")) .. " " .. tostring(pcall(vh.font, "x", 1000)))
vh.draw.text("hi", 0.1, 0.1, 0.03, 0xFFFFFFFF, 0, 64)
n("font arg " .. tostring(pcall(vh.draw.text, "hi", 0.1, 0.1, 0.03, 0xFFFFFFFF, 0, 10)))
local tex = vh.pixels(string.rep("\255\0\0\255", 4), 2, 2)
n("pixels " .. tostring(tex) .. " " .. tostring(vh.pixels(string.rep("\0", 4), 1, 1, tex)) .. " " ..
  tostring(pcall(vh.pixels, "abc", 2, 2)))
local w, h = vh.screen()
n("screen " .. w .. " " .. h)
vh.draw.clip(0, 0, 0.5, 0.5)
vh.draw.clip()
local m = vh.missions()[1]
n(string.format("missions %d %s %s %d %s", #vh.missions(), m.title, m.id, m.order, tostring(m.self_start)))
vh.anim.request("dict@a")
n("anim " .. tostring(vh.anim.loaded("dict@a")) .. " " .. tostring((vh.anim.play(vh.native("PLAYER::PLAYER_PED_ID"), "dict@a", "clip", {loop = true}))) ..
  " " .. tostring(vh.anim.playing(vh.native("PLAYER::PLAYER_PED_ID"), "dict@a", "clip")))
n("imports " .. table.concat(vh.imports().a or {}, ","))
n("label " .. tostring(vh.text_label(0x1234, "Mine")) .. " " .. tostring(vh.text_label_get(0x1234)) .. " " ..
  tostring(vh.text_label("PM_SETTINGS", "Two")) .. " " .. tostring(vh.text_label_get(0x999)) .. " " ..
  tostring(pcall(vh.text_label, 1, string.rep("x", 512))))
vh.text_label_clear(0x1234)
n("label cleared " .. tostring(vh.text_label_get(0x1234)))
)");
        L2Game lg;
        lg.hasPad = true;
        lh::Host lh2(lg);
        lh2.loadAll(g_root + L"\\l2");
        const uint32_t dict = 0;
        (void)dict;
        check("l2: vh.platform, vh.stats, vh.joaat(text, true), vh.native_id",
              lg.noted("platform windows") && lg.noted("stats 1 1 true") && lg.noted("joaat true true") &&
                  lg.noted("native_id true nil"), lg.notes.empty() ? "" : lg.notes.back());
        check("l2: vh.mem_string stops at the 0 byte; nil where it can't read",
              lg.noted("mem_string hello nil"));
        check("l2: vh.cancel_all stops every timer", lg.noted("cancel_all 2 false"));
        check("l2: vh.store.keys (sorted) and vh.store.clear", lg.noted("store a,b nil 0"));
        check("l2: vh.audio.playing, and vh.audio.move moves a sound at a place only",
              lg.noted("audio true true false false") && lg.sounds[2].x == 9);
        check("l2: vh.pad().kind", lg.noted("pad playstation"));
        check("l2: vh.font by family or file, nil when there is none, its number in vh.draw.text",
              lg.noted("font 64 nil false false") && lg.noted("font arg false") && lg.drew("text hi 0.10 0.10 0.03 FFFFFFFF 0 64"));
        check("l2: vh.pixels makes a picture, gives it new pixels, and checks the size",
              lg.noted("pixels 77 77 false") && lg.did.size() > 3);
        bool masked = false;
        for (auto& d : lg.did) masked |= d == "mask 512 65536";  // a quarter of the 512 x 512 grid
        check("l2: vh.screen, and vh.draw.clip masks a box then ends", lg.noted("screen 1280 720") && masked &&
              std::find(lg.did.begin(), lg.did.end(), "unmask") != lg.did.end());
        check("l2: vh.missions", lg.noted("missions 1 Gone Fishing int_chase 2 true"));
        check("l2: vh.imports names each mod's exports", lg.noted("imports hello"));
        check("w2: vh.text_label sets, reads back and clears a label; a text of 512 bytes is an error",
              lg.noted("label true Mine true nil false") && lg.noted("label cleared Settings"));
        lg.results[0xFF64BF35D8009017ull] = {1};  // HAS_ANIM_DICT_LOADED
        lg.results[0x593B6EB7211B62A3ull] = {1};  // IS_ENTITY_PLAYING_ANIM
        check("w2: a mod's labels stay until it closes", lg.set.size() == 1);
        lh2.loadAll(g_root + L"\\l2");  // "reload": on_unload newest first, then the mod again
        check("l2: vh.on_unload runs newest first on a reload", [&] {
            size_t a = lg.notes.size(), b = a;
            for (size_t i = 0; i < lg.notes.size(); i++) {
                if (lg.notes[i] == "unload last reload" && a == lg.notes.size()) a = i;
                if (lg.notes[i] == "unload first reload") b = i;
            }
            return a < b && b < lg.notes.size();
        }());
        bool played = false;
        for (auto& c : lg.calls) played |= c.first == 0xB818030E885E113Aull;  // PLAY_ENTITY_SCRIPTED_ANIM
        check("l2: vh.anim asks for the dictionary, plays the clip once it has loaded, and sees it playing",
              lg.noted("anim false false false") && lg.noted("anim true true true") && played);
    }

    // A reload from an edit: the old version's vh.on_unload runs before the new main.lua; an edit that doesn't compile
    // touches nothing
    {
        FakeGame og;
        CreateDirectoryW((g_root + L"\\order").c_str(), nullptr);
        put(L"order\\b\\main.lua", "vh.on_unload(function(why) vh.notify('b unload ' .. why) end)\nvh.notify('b load 1')\n");
        lh::Host oh(og);
        oh.loadAll(g_root + L"\\order");
        Sleep(20);
        put(L"order\\b\\main.lua", "vh.on_unload(function(why) vh.notify('b unload ' .. why) end)\nvh.notify('b load 2')\n");
        og.now += 600, oh.frame();
        auto at = [&](const char* s) {
            for (size_t i = 0; i < og.notes.size(); i++)
                if (og.notes[i] == s) return static_cast<int>(i);
            return -1;
        };
        check("reload: the old version's vh.on_unload runs before the new main.lua",
              at("b unload reload") >= 0 && at("b load 2") > at("b unload reload"));
        Sleep(20);
        put(L"order\\b\\main.lua", "vh.notify('b load 3'\n");
        const size_t notes = og.notes.size();
        og.now += 600, oh.frame();
        bool unloadedAgain = false;
        for (size_t i = notes; i < og.notes.size(); i++) unloadedAgain |= og.notes[i] == "b unload reload";
        check("reload: an edit that doesn't compile leaves the running version as it was", !unloadedAgain && oh.find("b")->on && at("b load 3") < 0);
    }

    // F3: the console's "lua" line, through the event bus: vicehook.lua.run in, vicehook.lua.result out
    {
        FakeGame cg;
        cg.bus = true;
        lh::Host ch(cg);
        CreateDirectoryW((g_root + L"\\f3").c_str(), nullptr);
        put(L"f3\\named\\main.lua", "count = 5\nlocal mine = print\nvh.on_frame(function() same = print == mine end)\n");
        ch.loadAll(g_root + L"\\f3");
        auto run = [&](const char* json) {
            cg.emitted.clear();
            ch.event("vicehook.lua.run", json);
            ch.frame();
            for (auto& e : cg.emitted)
                if (e.rfind("vicehook.lua.result ", 0) == 0) return e.substr(20);
            return std::string("(no answer)");
        };
        std::string r = run(R"x({"id":3,"code":"print('hi', 2) return 1 + 2, vh.version()"})x");
        check("f3: statements run, print and the return values come back", r == R"x({"id":3,"ok":true,"out":["hi\t2","3","0.9.0"]})x", r);
        r = run(R"x({"id":4,"code":"1 + 2"})x");
        check("f3: an expression gives its value", r == R"x({"id":4,"ok":true,"out":["3"]})x", r);
        r = run(R"x({"id":5,"code":"error('nope')"})x");
        check("f3: an error comes back with ok false and the message", r.rfind(R"x({"id":5,"ok":false,"out":[")x", 0) == 0 &&
              r.find("nope") != std::string::npos, r);
        r = run(R"x({"id":6,"code":"while true do end"})x");
        check("f3: an endless loop is stopped and said", r.rfind(R"x({"id":6,"ok":false)x", 0) == 0 && r.find("too long") != std::string::npos, r);
        r = run(R"x({"id":7,"code":"return os.execute ~= nil, io ~= nil"})x");
        check("f3: the code gets a mod's sandbox", r == R"x({"id":7,"ok":true,"out":["false","false"]})x", r);
        r = run(R"x({"id":8,"mod":"named","code":"count = count + 1 print('in', count)"})x");
        check("w11: with a mod named, the line runs in that mod and sees its globals", r == R"x({"id":8,"ok":true,"out":["in\t6"],"mod":"named"})x", r);
        r = run(R"x({"id":9,"mod":"named","code":"return same, count"})x");
        check("w11: the mod keeps its own print and the change after the line, and the answer names the mod", r == R"x({"id":9,"ok":true,"out":["true","6"],"mod":"named"})x", r);
        r = run(R"x({"id":10,"mod":"named","code":"error('nope')"})x");
        check("w11: an error in a named mod comes back and the mod keeps running",
              r.rfind(R"x({"id":10,"ok":false)x", 0) == 0 && r.find("nope") != std::string::npos && r.find(R"x(,"mod":"named"})x") != std::string::npos && ch.find("named")->on, r);
        r = run(R"x({"id":11,"mod":"nobody","code":"1"})x");
        check("w11: a mod that isn't running is said, with ok false", r == R"x({"id":11,"ok":false,"out":["no Lua mod nobody is running"]})x", r);
    }

    // ViceLua.asi's runner (lua/runner.h): the same host on a mods folder, standing aside while ViceMenu is loaded.
    {
        CreateDirectoryW((g_root + L"\\vl").c_str(), nullptr);
        CreateDirectoryW((g_root + L"\\vl\\scripts").c_str(), nullptr);
        put(L"vl\\scripts\\one\\main.lua", R"(
local cfg = vh.settings({{key = "shown", label = "Shown", default = true}})
vh.on_frame(function() if not said then said = true vh.notify("one frame " .. tostring(cfg.shown)) end end)
vh.hotkey("F7", function() vh.notify("one hotkey") end)
vh.on_key(function(k, down) if k == "A" and down then vh.notify("one key A") end end)
vh.ask_text("Name", "", function(t) vh.notify("asked " .. tostring(t)) end)
)");
        put(L"vl\\scripts\\two\\main.lua", "vh.notify('two ran')\n");
        put(L"vl\\ViceMenu.ini", "[mods]\noff = two\n[lua]\nmemory_mb = 32\n");
        FakeGame vg;
        vl::Runner r{vg, g_root + L"\\vl\\"};
        r.check(false);
        check("vicelua: runs the mods folder's scripts, minus what ViceMenu.ini switched off",
              r.host && vg.logged("Lua mods: 1 of 2 running") && !vg.noted("two ran") &&
                  r.host->memoryCap() == (32u << 20));
        r.key(0x76, true), r.key(0x76, false), r.key(0x41, true), r.key(0x41, false);
        r.frame();
        r.frame();
        check("vicelua: frames, hotkeys and vh.on_key run with no menu, and a settings page doesn't stop the mod",
              vg.noted("one frame true") && vg.noted("one hotkey") && vg.noted("one key A"));
        check("vicelua: vh.ask_text is dropped with no menu to ask", !vg.noted("asked") && [&] { std::string t1, t2; return !r.host->takeAsk(&t1, &t2); }());
        const size_t logs = vg.logs.size();
        r.check(true);
        r.check(true);
        check("vicelua: stands aside once ViceMenu is loaded, saying so once", !r.host && vg.logs.size() == logs + 1 &&
              vg.logs.back() == vl::kAside);
        r.key(0x76, true);
        r.frame();
        check("vicelua: nothing runs while it stands aside", r.hot.empty());
        r.check(false);
        check("vicelua: starts again when ViceMenu is gone", r.host && vg.logs.back() == "Lua mods: 1 of 2 running");
    }

    // Tidy up the temp folder.
    std::wstring cmd = L"cmd /c rmdir /s /q \"" + g_root + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi;
    if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 10000);
        CloseHandle(pi.hProcess), CloseHandle(pi.hThread);
    }
    printf("%s: %d passed, %d failed\n", g_fail ? "FAIL" : "PASS", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
