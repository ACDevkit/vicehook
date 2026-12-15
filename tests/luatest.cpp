// Lua mods without the game: menu/luahost.cpp with a stand-in game. Writes test mods into a temp folder, then checks
// load, the menu items, hotkeys, frames, files, reload, a failing mod turned off alone (file and line in the log), and
// the sandbox. build/Release/luatest.exe; prints PASS or FAIL.
#include <windows.h>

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

    bool noted(const std::string& s) const {
        for (auto& n : notes)
            if (n.find(s) != std::string::npos) return true;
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
    check("limit: an endless loop is stopped and the mod turned off", loop && !loop->on && g.logged("ran too long"));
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
