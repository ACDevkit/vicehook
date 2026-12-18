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

    // ---- tools/vh.d.lua (editor stubs) names every vh function the host has, and nothing it hasn't
    std::wstring apiList = g_root + L"\\apilist";
    CreateDirectoryW(apiList.c_str(), nullptr);
    put(L"apilist\\list\\main.lua", R"(
local names = {}
for k, v in pairs(vh) do
  if type(v) == "function" then names[#names + 1] = k
  elseif type(v) == "table" and (k == "draw" or k == "json" or k == "store" or k == "ui" or k == "audio" or k == "hud") then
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
