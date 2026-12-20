// VISE's Luau scripts without the game (lua/luauhost.cpp with a stand-in game): build/Release/luautest.exe
// With no argument: writes test scripts into a temp folder and checks ticks and vise.wait, timers, events, storage,
// natives with signatures, exports, vise.hot through a reload, require, a failing script and an endless loop.
// With a folder: loads every .luau in it (modules in its lib\) and says which load and which don't.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../lua/luauhost.h"

namespace {

int g_pass, g_fail;
void check(const char* what, bool ok, const std::string& detail = "") {
    printf("%s %s%s%s\n", ok ? "pass" : "FAIL", what, ok || detail.empty() ? "" : ": ", ok ? "" : detail.c_str());
    (ok ? g_pass : g_fail)++;
}

struct FakeGame : lh::Game {
    std::vector<std::string> logs, notes;
    uint64_t now = 1000;
    bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) override {
        if (id == 0x6471F11FF69D8A77ull) return ret[0] = 7, ret[1] = 9, true;  // PLAYER::PLAYER_PED_ID
        if (id == 0x6C660BB25792A0F9ull && n == 3) {                         // ENTITY::GET_ENTITY_COORDS
            const float v[4] = {1, 2, 3, 0};
            return memcpy(ret, v, 16), true;
        }
        if (id == 0x1111ull) return *why = "not in this game", false;
        return ret[0] = 0, true;
    }
    void notify(const std::string& t) override { notes.push_back(t); }
    void log(const std::string& t) override { logs.push_back(t); }
    bool spawn(lh::ModelKind, uint64_t, Vector3, float, Entity*) override { return false; }
    bool modelInfo(uint64_t, std::string*, lh::ModelKind*) override { return false; }
    bool findModel(const std::string&, uint64_t*, lh::ModelKind*) override { return false; }
    std::vector<uint32_t> parts(Entity, bool* full) override { return *full = false, std::vector<uint32_t>{}; }
    bool addPart(Entity, uint32_t) override { return false; }
    bool removePart(Entity, uint32_t) override { return false; }
    bool changeModel(uint64_t) override { return false; }
    bool backToOwn() override { return false; }
    uint64_t session() override { return 1; }
    uint64_t ticks() override { return now; }
    uint32_t version() override { return 0x001000; }
    void drawRect(float, float, float, float, uint32_t) override {}
    void drawLine(float, float, float, float, float, uint32_t) override {}
    void drawPoly(const float*, int, uint32_t) override {}
    void drawText(const std::string&, float, float, float, uint32_t, int, int) override {}
    void drawImage(int, float, float, float, float, float) override {}
    float textWidth(const std::string& s, float size) override { return static_cast<float>(s.size()) * size; }
    int texture(const std::wstring&) override { return -1; }
    bool pad(VhPad*) override { return false; }
    bool mouse(float*, float*, bool*, int*) override { return false; }
    void block(uint32_t, int) override {}
    std::vector<std::string> emitted;  // name, a space, the payload as JSON
    int emit(const std::string& n, const std::string& j) override { return emitted.push_back(n + " " + j), -1; }  // no bus: the host delivers itself
    std::map<uint32_t, std::string> labels;
    std::map<int, std::string> prompts;  // hudPromptFor and prompt handles, until cleared
    int nextHud = 1, pressed = 0;
    int hudShow(int kind, const std::string&, const std::string& text, float) override {
        if (kind == 200) prompts[nextHud] = text;
        return nextHud++;
    }
    void hudClear(int kind, int id) override { if (kind == 200) prompts.erase(id); }
    bool hudPromptPressed(int id) override { return id == pressed; }
    int promptFor(const std::string& text, uint32_t) override { return prompts[nextHud] = text, nextHud++; }
    int promptId(const std::string& text) const {
        for (auto& p : prompts) if (p.second == text) return p.first;
        return -1;
    }
    bool labelSet(uint32_t id, const std::string& text) override { return labels[id] = text, true; }
    void labelClear(uint32_t id) override { labels.erase(id); }
    bool labelGet(uint32_t id, std::string* out) override { return labels.count(id) && (*out = labels[id], true); }
    std::map<uint32_t, float> held;  // time-cycle variables; the game has only 0x1234
    std::vector<uint32_t> cleared;
    bool timecycleVarGet(uint32_t v, float* out) override { return v == 0x1234 && (*out = held.count(v) ? held[v] : 0.5f, true); }
    bool timecycleVarSet(uint32_t v, float x) override { return v == 0x1234 && (held[v] = x, true); }
    void timecycleVarClear(uint32_t v) override { cleared.push_back(v), held.erase(v); }
    bool memRead(uint64_t at, void* out, size_t n) override { return memcpy(out, reinterpret_cast<void*>(at), n), true; }
    bool logged(const std::string& s) const {
        for (auto& l : logs)
            if (l.find(s) != std::string::npos) return true;
        return false;
    }
};

std::wstring g_root;
void put(const std::wstring& rel, const std::string& text) {
    const std::wstring path = g_root + L"\\" + rel;
    CreateDirectoryW(path.substr(0, path.rfind(L'\\')).c_str(), nullptr);
    FILE* f = _wfopen(path.c_str(), L"wb");
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
}

const char* kMain = R"(
local helper = require("helper")
vise.log("hello " .. helper.name)
local n = 0
vise.on_tick(function(dt: number)
  n += 1
  if n == 1 then
    vise.wait(100)
    vise.log("waited")
  end
end)
vise.timer.after(50, function() vise.log("timer") end)
vise.events.on("t.ping", function(p) vise.log("ping " .. tostring(p.x)) end)
vise.events.emit("t.ping", {x = 3})
vise.events.on("t.bare", function(p) vise.log("bare " .. tostring(p)) end)
vise.events.emit("t.bare")
vise.storage.set("k", {a = 1})
vise.log("storage " .. tostring(vise.storage.get("k").a) .. " " .. #vise.storage.keys())
local me = vise.native.call("PLAYER::PLAYER_PED_ID", "->h")
vise.log("handle " .. #me .. " " .. tostring(vise.native.handle_valid(me)))
local x, y, z = vise.native.call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", me, true)
vise.log(string.format("coords %.1f %.1f %.1f", x, y, z))
vise.log("hash " .. vise.joaat("banshee") .. " " .. vise.mm3_64("banshee"))
vise.exports.provide("add", function(a, b) return a + b end)
vise.log("export " .. vise.exports.call("add", 2, 3))
local kept = vise.hot.take()
vise.log("hot " .. tostring(kept and kept.n))
vise.hot.keep(function() return {n = 7} end)
vise.on_unload(function(why) vise.log("unload " .. why) end)
local ok = pcall(vise.wait, 10)
vise.log("wait at load " .. tostring(ok))
local ok2, why2 = vise.gameui.page("t", "b", {"ok"})
vise.log("page " .. tostring(ok2) .. " " .. tostring(why2))
local ok3, err3 = pcall(vise.native.call, "NO::SUCH", "->")
vise.native.call("VISE::_SET_TEXT_LABEL", "u32,str->b", 0x2226FB22, "Ours")
local key = vise.gameui.text_key("Keyed")
vise.log("labels " .. vise.native.call("VISE::_GET_TEXT_LABEL", "u32->str", 0x2226FB22) .. " " .. tostring(key > 0))
vise.log("unknown native " .. tostring(ok3))
)";

int loadFolder(const wchar_t* dir) {
    FakeGame g;
    lu::Host h(g);
    h.loadAll(dir);
    int bad = 0;
    for (auto& s : h.scripts()) {
        printf("load %s %s%s%s\n", s->on ? "PASS" : "FAIL", s->name.c_str(), s->on ? "" : ": ", s->on ? "" : s->error.substr(0, 200).c_str());
        bad += !s->on;
    }
    for (int i = 0; i < 3; i++) g.now += 16, h.frame();  // a few frames: tick handlers and ui start
    int after = 0;
    for (auto& s : h.scripts()) {
        after += s->on;
        if (!s->on && !s->error.empty() && s->L == nullptr) continue;
        if (!s->on) printf("off after frames: %s: %s\n", s->name.c_str(), s->error.substr(0, 300).c_str());
    }
    printf("%s: %d of %d load, %d still on after 3 frames\n", bad ? "FAIL" : "PASS", static_cast<int>(h.scripts().size()) - bad,
           static_cast<int>(h.scripts().size()), after);
    return bad;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) return loadFolder(argv[1]);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_root = std::wstring(tmp) + L"vh-luautest-" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_root.c_str(), nullptr);
    put(L"lib\\helper.luau", "return {name = \"helper\"}\n");
    put(L"main.luau", kMain);
    put(L"bad.luau", "local x = 1\nerror(\"boom\")\n");
    put(L"loop.luau", "vise.on_tick(function() while true do end end)\n");
    put(L"typo.luau", "local = 2\n");

    FakeGame g;
    lu::Host h(g);
    const int running = h.loadAll(g_root);
    check("load: main and loop run; a script that fails at load and one that doesn't compile don't", running == 2,
          std::to_string(running));
    check("load: require finds scripts/lib", g.logged("hello helper"));
    check("load: the failing script's error names its file and line", g.logged("bad.luau:2: boom"));
    check("natives: a handle comes back as 16 bytes and is valid", g.logged("handle 16 true"));
    check("natives: h,b->v3 passes the handle and gives three numbers", g.logged("coords 1.0 2.0 3.0"));
    check("natives: an unknown name is an error a script can pcall", g.logged("unknown native false"));
    check("hashes: joaat, and mm3_64 gives the game's model key", g.logged("hash 3253274834 0x4892BE1F9E76DE37"));
    check("storage: set and get a copy, keys", g.logged("storage 1 1"));
    check("exports: a script's function by name", g.logged("export 5"));
    check("text labels: VISE::_SET/_GET_TEXT_LABEL and gameui.text_key", g.logged("labels Ours true") && g.labels.size() == 2);
    check("vise.wait at load is an error; ViceHook's missing parts answer false and why",
          g.logged("wait at load false") && g.logged("page false not in ViceHook yet"));
    g.now += 16, h.frame();
    check("events: emitted at load, heard in the next frame", g.logged("ping 3"));
    check("events: an emit with no payload is a null one: the script goes on, a listener gets nil", g.logged("bare nil"));
    check("loop: an endless tick handler turns its script off alone", g.logged("Luau script loop turned off") &&
          h.find("main")->on);
    g.now += 60, h.frame();
    check("timers: vise.timer.after runs when due", g.logged("timer"));
    check("ticks: vise.wait parks the handler", !g.logged("waited"));
    g.now += 100, h.frame();
    check("ticks: and it goes on when the time is up", g.logged("waited"));
    // An edit: on_unload("reload") and vise.hot.keep's value reach the new version
    Sleep(20);
    put(L"main.luau", std::string(kMain) + "\n-- edited\n");
    g.now += 600, h.frame();
    check("reload: an edited script reloads, vise.on_unload first", g.logged("unload reload") && g.logged("Luau script main reloaded"));
    check("reload: vise.hot.keep's value comes back through vise.hot.take", g.logged("hot 7"));
    std::string text;
    {
        FILE* f = _wfopen((g_root + L"\\.data\\main.json").c_str(), L"rb");
        char b[256] = "";
        if (f) fread(b, 1, sizeof(b) - 1, f), fclose(f);
        text = b;
    }
    check("storage: kept in .data\\<script>.json", text.find("\"k\":{\"a\":1}") != std::string::npos, text);

    // vise.gameui.group and a HUD message with answers: a prompt per choice, a poll that gives the one pressed
    {
        put(L"hud\\hud.luau", R"x(
local g = vise.gameui
local gid = g.group("Pick", {"Yes", "No"})
local nid = g.hud(7, "T", "Q?", nil, 30, {"A1", "A2", "A3"})
g.prompt("plain")
vise.on_tick(function() vise.log("poll " .. tostring(g.group_poll(gid)) .. " " .. tostring(g.hud_poll(nid))) end)
)x");
        FakeGame hg;
        {
            lu::Host hh(hg);
            hh.loadAll(g_root + L"\\hud");
            check("gameui.group: a prompt per choice, the heading before each", hg.promptId("Pick Yes") > 0 && hg.promptId("Pick No") > 0 &&
                  hg.promptId("A3") > 0 && hg.prompts.size() == 6, std::to_string(hg.prompts.size()));
            hg.now += 16, hh.frame();
            check("gameui.group_poll and hud_poll: 0 while nothing is pressed", hg.logged("poll 0 0"));
            hg.pressed = hg.promptId("Pick No");
            hg.now += 16, hh.frame();
            check("gameui.group_poll: the choice pressed, 1-based, and the group's prompts go", hg.logged("poll 2 0") &&
                  hg.promptId("Pick Yes") < 0 && hg.promptId("Pick No") < 0);
            hg.pressed = hg.promptId("A3");
            hg.now += 16, hh.frame();
            check("gameui.hud_poll: the answer pressed; a closed group polls false", hg.logged("poll false 3") && hg.promptId("A1") < 0);
        }
        check("gameui: a script's prompts go when it closes", hg.prompts.empty(), std::to_string(hg.prompts.size()));
    }

    // VISE::_SET/_CLEAR_TIMECYCLE_VAR_OVERRIDE and _GET_TIMECYCLE_VAR on W6's exports; held ones go when the host closes
    {
        put(L"cycle\\cycle.luau", R"x(
local SET, CLEAR, GET = "VISE::_SET_TIMECYCLE_VAR_OVERRIDE", "VISE::_CLEAR_TIMECYCLE_VAR_OVERRIDE", "VISE::_GET_TIMECYCLE_VAR"
local before = vise.native.call(GET, "u32->f32", 0x1234)
local set = vise.native.call(SET, "u32,f32->b", 0x1234, -3)
local now = vise.native.call(GET, "u32->f32", 0x1234)
local none = vise.native.call(GET, "u32->f32", 0x9999)
local c1 = vise.native.call(CLEAR, "u32->b", 0x1234)
local c2 = vise.native.call(CLEAR, "u32->b", 0x1234)
local unknown = vise.native.call(SET, "u32,f32->b", 0x9999, 1)
vise.native.call(SET, "u32,f32->b", 0x1234, 2)
vise.log(string.format("timecycle %.1f %s %.1f %s %s %s %s", before, tostring(set), now, tostring(none ~= none), tostring(c1),
  tostring(c2), tostring(unknown)))
)x");
        FakeGame cg;
        {
            lu::Host ch(cg);
            ch.loadAll(g_root + L"\\cycle");
            check("timecycle: VISE::_GET/_SET/_CLEAR on W6: read, held and read back, NaN and false for an unknown one, a second clear false",
                  cg.logged("timecycle 0.5 true -3.0 true true false false"));
            check("timecycle: _CLEAR gives back only the variable named", cg.cleared.size() == 1 && cg.cleared[0] == 0x1234);
        }
        check("timecycle: a variable still held goes back when the host closes", cg.cleared.size() == 2 && cg.held.empty());
    }

    // tests/luaumods/vh-luautest.luau, the script the self-test's "luau" part drives in the game, on the stand-in
    {
        std::string text;
        if (FILE* f = fopen("tests/luaumods/vh-luautest.luau", "rb")) {
            char b[4096];
            for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) text.append(b, n);
            fclose(f);
        }
        put(L"part\\vh-luautest.luau", text);
        FakeGame pg;
        lu::Host ph(pg);
        ph.loadAll(g_root + L"\\part");
        for (int i = 0; i < 3; i++) pg.now += 200, ph.frame();
        ph.event("vhluau.start", "{}");
        for (int i = 0; i < 3; i++) pg.now += 100, ph.frame();
        int ok = 0;
        bool ready = false;
        std::string bad;
        for (auto& e : pg.emitted) {
            ready |= e.rfind("vhluau.ready ", 0) == 0;
            if (e.rfind("vhluau.check \"", 0) == 0) e[14] == '1' ? ok++ : (bad += e + "; ", 0);
        }
        check("luau part: tests/luaumods/vh-luautest.luau reports 9 checks, all pass, then ready (run from the repo's root)",
              ready && ok == 9 && bad.empty(), std::to_string(ok) + " pass; " + bad);
    }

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
