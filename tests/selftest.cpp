// Offline checks, no game code runs:
//   selftest.exe                                   the console's argument parser and the name table
//   selftest.exe <path>\game_scarlett_master.exe   also the native scan against a game dump (maps
//                                                  the exe as an image, binds natives by id as in game)
#include "../src/core.cpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <thread>

namespace {

int g_failed;

// %TEMP%\vh-selftest-<pid>\name: two selftests at once (worktrees side by side) must not share a file.
std::wstring scratch(const wchar_t* name) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"vh-selftest-" + std::to_wstring(GetCurrentProcessId());
    static bool swept = false;  // earlier runs' folders, whose process is gone (this run's copies of ViceHook.dll stay loaded)
    for (std::error_code e; !swept; swept = true)
        for (auto& d : std::filesystem::directory_iterator(tmp, e)) {
            const std::wstring n = d.path().filename().wstring();
            if (n.rfind(L"vh-selftest-", 0) != 0) continue;
            HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(n.c_str() + 12, nullptr, 10));
            const bool running = p && WaitForSingleObject(p, 0) == WAIT_TIMEOUT;
            if (p) CloseHandle(p);
            if (!running) std::filesystem::remove_all(d.path(), e);
        }
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\" + name;
}

void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

uint64_t f32(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    return b;
}

// For the length of a test: this thread is the script thread, as a plugin's fiber or keyboard handler would be.
struct OnScriptThread {
    DWORD was = g_tickThread;
    OnScriptThread() { g_tickThread = GetCurrentThreadId(); }
    ~OnScriptThread() { g_tickThread = was; }
};

void fakeWatcher(uint64_t, const uint64_t* args, int argc, const uint64_t* ret);

// The exports for the script thread only refuse a call from any other: they change state the tick owns.
void offThreadTests() {
    VhPad pad;
    memset(&pad, 0xAB, sizeof(pad));
    VhFlow fl{1, 1, 1, 1};
    char out[64] = "";
    expect(holdGameSaves(10000) == 0xFFFFFFFFu && !nativeWatch(0x1111, &fakeWatcher) && !setHookKey(VH_KEY_RELOAD, 'R') &&
               !getPadState(&pad) && pad.buttons == 0 && pad.thumbRY == 0,
           "off the script thread: holdGameSaves, nativeWatch, setHookKey and getPadState refuse (pad all zero)");
    expect(!addStoryCash() && !getFlowState(&fl) && !fl.running && !setFlowRunning(TRUE) &&
               getFlowActiveNodes(nullptr, 0) == -1 && flowRun("arm clear", out, sizeof(out)) == 0 &&
               strstr(out, "script thread") && getVehicleParts(Entity{1, 1}, nullptr, 0) == -1 &&
               !addVehiclePart(Entity{1, 1}, 1) && !removeVehiclePart(Entity{1, 1}, 1),
           "off the script thread: the story, flow and vehicle part exports refuse");
}

void parserTests() {
    indexTable();
    auto look = [](const std::string& w, char t, uint64_t out[2]) {
        if (w == "me" && t == 'e') return out[0] = 1, out[1] = 2, true;
        if (w == "$1") return out[0] = 7, out[1] = 8, true;
        return false;
    };
    auto cells = [&](const char* params, const char* line, std::vector<uint64_t> want) {
        std::vector<uint64_t> got;
        std::string err;
        bool ok = consoleArgs(params, consoleTokens(line), 1, look, got, err) && got == want;
        expect(ok, line);
    };
    auto fails = [&](const char* params, const char* line) {
        std::vector<uint64_t> got;
        std::string err;
        bool failed = !consoleArgs(params, consoleTokens(line), 1, look, got, err) && !err.empty();
        expect(failed, (std::string(line) + " is refused: " + err).c_str());
    };
    cells("iii", "SET_CLOCK_TIME 12 0 0", {12, 0, 0});
    cells("iii", "SET_CLOCK_TIME(12, 0, 0)", {12, 0, 0});
    cells("i", "X -1", {0xFFFFFFFFull});
    cells("h", "X \"adder\"", {0xB779A091ull});
    cells("h", "X 0xB779A091", {0xB779A091ull});
    cells("h", "X 0x6B13B6B43F959856", {0x6B13B6B43F959856ull});  // a 64-bit model key stays whole
    cells("i", "X 0x6B13B6B43F959856", {0x3F959856ull});
    cells("f", "X 1.5", {f32(1.5f)});
    cells("f", "X 2", {f32(2.f)});
    cells("eb", "X me false", {1, 2, 0});
    cells("eb", "X 0 on", {0, 0, 1});
    cells("e", "X 1f:2a", {0x1f, 0x2a});
    cells("vf", "X 1 2 3 4", {f32(1.f) | f32(2.f) << 32, f32(3.f), f32(4.f)});
    cells("vf", "X $1 2", {7, 8, f32(2.f)});
    cells("a", "X 0x7FFFFFFFFFFFFFFF", {0x7FFFFFFFFFFFFFFFull});
    cells("a", "X 1.5f", {f32(1.5f)});
    fails("ii", "X 1");
    fails("i", "X 1 2");
    fails("f", "X abc");
    fails("v", "X 1 2");
    fails("e", "X somebody");
    uint64_t c[3] = {5, 1, 0xFFFFFFFF};
    expect(formatCells("ibi", c, 3) == "5, true, -1", "formatCells ibi");
    uint64_t key = 0x6B13B6B43F959856ull;
    expect(formatCells("h", &key, 1) == "0x6B13B6B43F959856", "formatCells shows a 64-bit model key whole");
    expect(formatCells("i", c, 3) == "5, 1, 0xFFFFFFFF", "formatCells: cells that don't fit the types show raw");
    expect(!mapMarkerMove(5, Vector3{}) && !mapMarkerRemove(5) && !mapMarkerName(5, 1), "map markers: FALSE for an id mapMarkerAdd did not give (no native is called)");
    auto n = nativeByName("SET_ENTITY_COORDS");
    expect(n && n->id == 0xF9F5FD94F97BC258ull && std::string(n->params) == "evbbbbf", "name table: SET_ENTITY_COORDS");
    auto un = nativeByName("_0XF8D9720AB9633C40");  // the console upper-cases what is typed
    expect(un && un->id == 0xF8D9720AB9633C40ull, "name table: an unnamed native by its typed name");
    expect(cellsOf("v") == 2 && cellsOf("") == 0 && cellsOf("c4") == 4 && cellsOf("i") == 1, "cellsOf");
}

__declspec(noinline) void fakeNative(NativeContext* c) { c->ret[0] = c->args[0] + 1; }

int g_watchCalls;
uint64_t g_watchArg, g_watchRet;
void fakeWatcher(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    g_watchCalls++, g_watchArg = argc ? args[0] : 0, g_watchRet = ret[0];
}

// The tracer's thunk and hook on a stand-in handler: counts, dedups, skips our own calls.
// Writes its first argument, and that plus 1, where its second points.
__declspec(noinline) void fakeFill(NativeContext* c) {
    auto out = reinterpret_cast<uint64_t*>(c->args[1]);
    out[0] = c->args[0], out[1] = c->args[0] + 1;
    c->ret[0] = 1;
}

void tracerTests() {
    OnScriptThread here;
    g_dir = scratch(L"vh-tracetest");
    CreateDirectoryW(g_dir.c_str(), nullptr);
    std::wstring log = g_dir + L"\\ViceTrace.log";
    DeleteFileW(log.c_str());
    MH_Initialize();
    g_natives[0x1111] = reinterpret_cast<void*>(&fakeNative);
    expect(traceNatives("0x1111").find("tracing 1 natives") == 0, "trace a native by id");
    void (*volatile call)(NativeContext*) = &fakeNative;
    auto run = [&](uint64_t arg) {
        uint64_t args[1] = {arg}, ret[4] = {};
        NativeContext c{args, ret, 1, 1};
        call(&c);
        return ret[0];
    };
    expect(run(41) == 42 && run(41) == 42 && run(7) == 8, "traced handler still works");
    t_ours = true;
    run(99);
    t_ours = false;
    expect(traceStop().find("stopped tracing 1") == 0, "untrace");
    expect(run(5) == 6, "handler works after untrace");
    std::string text;
    if (FILE* f = _wfopen(log.c_str(), L"r")) {
        char b[512];
        while (fgets(b, sizeof(b), f)) text += b;
        fclose(f);
    }
    auto count = [&](const char* s) {
        size_t n = 0;
        for (size_t at = text.find(s); at != std::string::npos; at = text.find(s, at + 1)) n++;
        return n;
    };
    expect(count("_0x0000000000001111(41) -> 42") == 1, "a call is logged once with its argument and result");
    expect(count("_0x0000000000001111(7) -> 8") == 1, "a different call is logged");
    expect(count("(99)") == 0 && count("(5)") == 0, "our own calls and calls after untrace are not logged");
    expect(count("called 3 times") == 1, "the total counts the game's calls only");
    // nativeWatch on the same stand-in
    expect(nativeWatch(0x1111, &fakeWatcher) && nativeWatch(0x1111, &fakeWatcher) && run(20) == 21 && g_watchCalls == 1 &&
           g_watchArg == 20 && g_watchRet == 21, "nativeWatch: the watcher gets a game call's argument and result, once");
    t_ours = true;
    run(1);
    t_ours = false;
    expect(g_watchCalls == 1, "nativeWatch: our own calls are not shown");
    traceNatives("0x1111");
    run(30);
    traceStop();
    expect(run(31) == 32 && g_watchCalls == 3, "nativeWatch: tracing and untracing the native leaves it watched");
    expect(!nativeWatch(0x2222, &fakeWatcher) && !nativeWatch(0x1111, nullptr), "nativeWatch: FALSE for an unknown native or no watcher");
    // phoneAppAdd: the app list's shape check on a stand-in list of two boxed tiles, and the refusals without a game
    {
        uint64_t tiles[2][4] = {{0x1000, 0xDE4C1007, 0, 0x100}, {0x1000, 0xA4FEB6F7, 0, 0x100}};
        uint64_t boxes[2][2] = {{0x2000, reinterpret_cast<uint64_t>(tiles[0])}, {0x2000, reinterpret_cast<uint64_t>(tiles[1])}};
        uint64_t data[5 + 16] = {0, 16}, list[3] = {0x3000, reinterpret_cast<uint64_t>(data), (7ull << 32) | 2};
        data[5] = reinterpret_cast<uint64_t>(boxes[0]), data[6] = reinterpret_cast<uint64_t>(boxes[1]);
        uint32_t last = 0;
        expect(phoneListCount(reinterpret_cast<uint64_t>(list), &last) == 2 && last == 0xA4FEB6F7, "phone apps: a list of boxed tiles is read, with its last id");
        boxes[1][0] = 0x2008;
        expect(!phoneListCount(reinterpret_cast<uint64_t>(list), nullptr), "phone apps: boxes of two types are not the app list");
        boxes[1][0] = 0x2000, list[2] = 17;
        expect(!phoneListCount(reinterpret_cast<uint64_t>(list), nullptr) && !phoneListCount(8, nullptr), "phone apps: a count above the room, or no pointer, is not the app list");
        expect(!phoneAppAdd(0, 1) && !phoneAppRemove(5) && phoneAppShown(5) == -1, "phone apps: FALSE for id 0 and for removing an id that was not added; -1 shown");
    }
    watchersDrop();
    expect(run(2) == 3 && g_watchCalls == 3, "nativeWatch: a reload forgets the watcher, and the handler still works");
    g_natives.erase(0x1111);
    // A native with a pointer argument (EVENTS_UI_PEEK_MESSAGE: hash, any -> bool): what it wrote there is logged,
    // and a call is distinct by that, not by where the buffer is.
    constexpr uint64_t kPeek = 0x0D8086C86FDC8EFCull;
    g_natives[kPeek] = reinterpret_cast<void*>(&fakeFill);
    void (*volatile fill)(NativeContext*) = &fakeFill;
    expect(traceNatives("EVENTS_UI_PEEK_MESSAGE").find("tracing 1 natives") == 0, "trace a native by name");
    uint64_t bufA[4] = {}, bufB[4] = {};
    for (auto [buf, value] : {std::pair<uint64_t*, uint64_t>{bufA, 0x111111}, {bufB, 0x111111}, {bufA, 0x222222}}) {
        uint64_t args[2] = {value, reinterpret_cast<uint64_t>(buf)}, ret[4] = {};
        NativeContext c{args, ret, 2, 1};
        fill(&c);
    }
    traceStop();
    text.clear();
    if (FILE* f = _wfopen(log.c_str(), L"r")) {
        char b[512];
        while (fgets(b, sizeof(b), f)) text += b;
        fclose(f);
    }
    expect(count("*arg1 = 0x111111, 0x111112, 0, 0") == 1,
           "what a pointer argument points to after the call is logged, once for two buffers with the same answer");
    expect(count("*arg1 = 0x222222, 0x222223, 0, 0") == 1, "another answer in the same buffer is a distinct call");
    g_natives.erase(kPeek);
}

int g_saveCalls, g_autoCalls, g_autoArgc = -1;
uint64_t g_saveAnswer = 1, g_autoAnswer = 1;
__declspec(noinline) void fakeQueueSave(NativeContext* c) { g_saveCalls++, c->ret[0] = g_saveAnswer; }
__declspec(noinline) void fakeAutosave(NativeContext* c) { g_autoCalls++, g_autoArgc = c->argc, c->ret[0] = g_autoAnswer; }

// holdGameSaves on a stand-in for _QUEUE_SAVEGAME_OPERATION: a game call is held, ours is not, and a held save is
// queued at the first tick the hold is off (again the tick after if the game refuses it).
void saveHoldTests() {
    OnScriptThread here;
    g_natives[0x25B9A814D864F969ull] = reinterpret_cast<void*>(&fakeQueueSave);
    g_natives[0xC558FB942845F764ull] = reinterpret_cast<void*>(&fakeAutosave);
    expect(holdGameSaves(0) == 0 && g_saveCalls == 0, "no hold: nothing hooked, nothing waiting");
    expect(holdGameSaves(10000) == 0, "hold: the native is hooked");
    void (*volatile call)(NativeContext*) = &fakeQueueSave;
    auto game = [&](uint64_t op) {
        uint64_t args[1] = {op}, ret[4] = {};
        NativeContext c{args, ret, 1, 1};
        call(&c);
        return ret[0];
    };
    expect(game(1) == 1 && g_saveCalls == 0, "held: the game's call says queued and doesn't run");
    t_ours = true;
    game(0);
    t_ours = false;
    expect(g_saveCalls == 1, "a plugin's own call is never held");
    expect(game(7) == 1 && g_saveCalls == 2, "an op the game refuses anyway goes through");
    expect(holdGameSaves(10000) == 2, "the held save is reported (bit 1)");
    traceTick();
    expect(g_saveCalls == 2, "still held: nothing queued at the tick");
    traceNatives("0x25B9A814D864F969");
    traceStop();
    expect(game(1) == 1 && g_saveCalls == 2, "untracing keeps the hold's hook");
    g_saveAnswer = 0;
    holdGameSaves(0);
    traceTick();
    expect(g_saveCalls == 3 && holdGameSaves(0) == 2, "released: queued at the tick; the game refused, so it waits");
    g_saveAnswer = 1;
    traceTick();
    expect(g_saveCalls == 4 && holdGameSaves(0) == 0, "queued again the next tick, and nothing waits");
    expect(game(1) == 1 && g_saveCalls == 5, "no hold: the game's call runs");

    // The free-roam autosave, _0xC558FB942845F764 (no arguments): held as bit 2, made again at release, dropped on ask.
    void (*volatile autoCall)(NativeContext*) = &fakeAutosave;
    auto autosave = [&] {
        uint64_t ret[4] = {};
        NativeContext c{nullptr, ret, 0, 1};
        autoCall(&c);
        return ret[0];
    };
    expect(autosave() == 1 && g_autoCalls == 1, "no hold: the game's autosave runs");
    holdGameSaves(10000);
    expect(autosave() == 1 && g_autoCalls == 1 && holdGameSaves(10000) == 4, "held: bit 2, it doesn't run");
    expect(game(2) == 1 && g_saveCalls == 6 && holdGameSaves(10000) == 4, "the queue's op 2 isn't taken for the autosave");
    holdGameSaves(0);
    traceTick();
    expect(g_autoCalls == 2 && g_autoArgc == 0 && holdGameSaves(0) == 0, "released: made once, with no arguments");
    holdGameSaves(10000);
    autosave();
    game(0);
    dropHeldSaves(4);
    expect(holdGameSaves(0) == 1, "dropped: only op 0 still waits");
    traceTick();
    expect(g_autoCalls == 2 && g_saveCalls == 7 && holdGameSaves(0) == 0, "the dropped autosave isn't made; op 0 is");
    // Refused again and again: retried each tick, then dropped (the give-up time shortened for the test).
    saveGiveUpForTest(300);
    holdGameSaves(10000);
    autosave();
    g_autoAnswer = 0;
    holdGameSaves(0);
    traceTick();
    traceTick();
    expect(g_autoCalls == 4 && holdGameSaves(0) == 4, "refused: tried each tick, still waiting");
    Sleep(350);
    traceTick();
    expect(g_autoCalls == 5 && holdGameSaves(0) == 0, "refused past the give-up time: dropped");
    g_autoAnswer = 1;
    saveGiveUpForTest(10000);
    traceNatives("0xC558FB942845F764");
    traceStop();
    holdGameSaves(10000);
    expect(autosave() == 1 && g_autoCalls == 5 && holdGameSaves(0) == 4, "untracing keeps the autosave's hook");
    traceTick();
    expect(g_autoCalls == 6, "and it is made at release");
    expect(autosaveRunning() == -1, "autosaveRunning: -1 before the engine pattern is found");
}

bool g_faultNow;
int g_flakyCalls;
__declspec(noinline) void flakyNative(NativeContext* c) {
    g_flakyCalls++;
    if (g_faultNow) *static_cast<volatile int*>(nullptr) = 1;
    c->ret[0] = 7;
}

void fakeBlipAdd(NativeContext* c) { c->ret[0] = 5; }
void fakeRemoveBlip(NativeContext* c) { *reinterpret_cast<uint64_t*>(c->args[0]) = 0; }

// Issue #58: the map-marker exports refuse calls off the script thread, also for an id they gave.
void markerThreadTests() {
    g_tickThread = GetCurrentThreadId();
    static Script standIn{nullptr, nullptr};
    g_current = &standIn;
    g_natives[0x09692FFDAAB262ACull] = reinterpret_cast<void*>(&fakeBlipAdd);     // BLIP_ADD_FOR_COORDS
    g_natives[0xB8555AB50D3C3625ull] = reinterpret_cast<void*>(&fakeRemoveBlip);  // REMOVE_BLIP
    const int id = mapMarkerAdd(Vector3{}, 0);
    expect(id == 5, "map markers: mapMarkerAdd on the script thread");
    bool refused = false;
    std::thread([&] {
        refused = !mapMarkerAdd(Vector3{}, 0) && !mapMarkerAddForEntity(Entity{1, 1}, 0) &&
                  !mapMarkerMove(id, Vector3{}) && !mapMarkerName(id, 1) && !mapMarkerRemove(id);
    }).join();
    expect(refused, "map markers: 0/FALSE off the script thread, also for an id mapMarkerAdd gave");
    expect(mapMarkerName(id, 1) && mapMarkerRemove(id), "map markers: the marker is still there on the script thread");
    g_natives.erase(0x09692FFDAAB262ACull);
    g_natives.erase(0xB8555AB50D3C3625ull);
    g_current = nullptr;
    g_tickThread = 0;
}

// Issue #9: a native that faults 3 plugin calls in a row is not called again; the console's calls
// neither count nor are cut off.
void cutoffTests() {
    g_tickThread = GetCurrentThreadId();
    static Script standIn{nullptr, nullptr};
    g_current = &standIn;  // a script is running (nativeCall also notes its module for the crash report)
    g_natives[0x2222] = reinterpret_cast<void*>(&flakyNative);
    auto call = [](bool counted) {
        nativeInit(0x2222);
        return (counted ? nativeCall() : nativeCallUncounted())[0];
    };
    g_faultNow = true;
    call(true), call(true);
    expect(nativeLastFault() == static_cast<int>(EXCEPTION_ACCESS_VIOLATION), "a fault is caught and reported");
    {
        std::vector<std::pair<uint64_t, std::string>> said;
        logHistory(0, &said);
        bool where = false;
        for (auto& l : said) where |= l.second.find("native 0x0000000000002222: faulted (0xC0000005) at ") != std::string::npos &&
                                      l.second.find(", writing 0x0") != std::string::npos;
        expect(where, "a fault's log line says where it was and the address written");
    }
    g_faultNow = false;
    expect(call(true) == 7, "a success after two faults: still called");
    g_faultNow = true;
    call(true), call(true);
    for (int i = 0; i < 5; i++) call(false);
    g_faultNow = false;
    expect(call(true) == 7, "the console's faults don't count");
    g_faultNow = true;
    call(true), call(true), call(true);
    g_faultNow = false;
    int before = g_flakyCalls;
    expect(call(true) == 0 && g_flakyCalls == before, "after 3 faults in a row it is not called again");
    expect(call(false) == 7, "the console still reaches it");
    g_natives.erase(0x2222);
    g_current = nullptr;
    g_tickThread = 0;
}

// blockGameKey through the real GetAsyncKeyState hook, with a stand-in key reader that holds Up (no key is pressed):
// what the game reads (any caller of GetAsyncKeyState) against what ViceHook reads (keyDownRaw).
SHORT WINAPI upHeld(int vk) { return vk == VK_UP ? static_cast<SHORT>(0x8000) : 0; }
SHORT WINAPI shiftHeld(int vk) { return vk == VK_SHIFT ? static_cast<SHORT>(0x8000) : 0; }
SHORT WINAPI ctrlHeld(int vk) { return vk == VK_CONTROL ? static_cast<SHORT>(0x8000) : 0; }

// keyToText with SOURCE as the held keys: "<length>:<text>".
std::string typed(SHORT(WINAPI* source)(int), DWORD vk, int cap = 8) {
    char b[8] = "?";
    inputKeySourceForTest(source);
    return std::to_string(keyToText(vk, b, cap)) + ":" + b;
}

void inputTests() {
    inputStart();  // hooks GetAsyncKeyState in this process, as in the game's
    inputKeySourceForTest(&upHeld);
    auto game = [](int vk) { return GetAsyncKeyState(vk) < 0; };
    inputEndFrame();
    expect(game(VK_UP) && keyDownRaw(VK_UP), "no block: the game sees Up held");
    blockGameKey(VK_UP);
    blockGameKey(VK_RETURN);
    inputEndFrame();  // the frame the menu asked it in
    expect(!game(VK_UP) && keyDownRaw(VK_UP), "Up blocked: the game sees nothing, ViceHook still sees Up held");
    inputEndFrame();  // a frame with no block asked (the menu closed)
    expect(game(VK_UP), "the block lapses the next frame: the game sees Up again");
    blockGameKey(VK_RETURN);
    inputEndFrame();
    expect(game(VK_UP), "a block on another key leaves Up to the game");
    {   // The mouse hook: buttons and wheel kept; VH_BLOCK_MOUSE eats clicks and wheel over the game's window, but not a
        // release whose press the game got
        auto over = +[](POINT) { return true; };
        MSLLHOOKSTRUCT m{};
        VhMouse ms{sizeof(VhMouse)};
        getMouseState(&ms);
        const int32_t wheel0 = ms.wheel;
        inputEndFrame(), inputEndFrame();
        const bool pressThrough = mouseHookForTest(WM_LBUTTONDOWN, &m, over) == 0;
        blockGameInput(VH_BLOCK_MOUSE);
        inputEndFrame();
        const bool releaseThrough = mouseHookForTest(WM_LBUTTONUP, &m, over) == 0;
        const bool rightEaten = mouseHookForTest(WM_RBUTTONDOWN, &m, over) == 1;
        getMouseState(&ms);
        const bool rightSeen = (ms.buttons & 2) != 0;
        const bool rightUpEaten = mouseHookForTest(WM_RBUTTONUP, &m, over) == 1;
        m.mouseData = MAKELONG(0, WHEEL_DELTA);
        const bool wheelEaten = mouseHookForTest(WM_MOUSEWHEEL, &m, over) == 1;
        const bool notOver = mouseHookForTest(WM_MBUTTONDOWN, &m, +[](POINT) { return false; }) == 0;
        mouseHookForTest(WM_MBUTTONUP, &m, over);
        getMouseState(&ms);
        expect(pressThrough && releaseThrough && rightEaten && rightSeen && rightUpEaten && wheelEaten && notOver &&
                   ms.wheel == wheel0 + WHEEL_DELTA && ms.buttons == 0 && !getMouseState(nullptr),
               "mouse: VH_BLOCK_MOUSE eats clicks and the wheel over the game, not a release the game saw pressed; getMouseState sees them all");
        inputEndFrame(), inputEndFrame();
        expect(mouseHookForTest(WM_LBUTTONDOWN, &m, over) == 0, "mouse: the block lapses the next frame");
        mouseHookForTest(WM_LBUTTONUP, &m, over);
        // VH_BLOCK_MOUSE_POINTER: under a layer holding the cursor at 640 360, a move to 650 355 is kept from the game and
        // moves getMouseState's own pointer 10 right and 5 up from the centre; not held, moves reach the game
        auto held = +[](POINT* c) { return c->x = 640, c->y = 360, true; };
        auto free = +[](POINT* c) { return c->x = 640, c->y = 360, false; };
        float px = 0, py = 0;
        pointerStep(false, 1000, 500, &px, &py);
        blockGameInput(VH_BLOCK_MOUSE_POINTER);
        inputEndFrame();
        m.pt = {650, 355};
        const bool moveEaten = mouseHookForTest(WM_MOUSEMOVE, &m, over, held) == 1;
        const bool freeThrough = mouseHookForTest(WM_MOUSEMOVE, &m, over, free) == 0;
        const bool clickEaten = mouseHookForTest(WM_LBUTTONDOWN, &m, over, held) == 1;
        mouseHookForTest(WM_LBUTTONUP, &m, over, held);
        const bool stepped = pointerStep(true, 1000, 500, &px, &py) && std::fabs(px - 0.51f) < 1e-4f && std::fabs(py - 0.49f) < 1e-4f;
        const bool offDrops = !pointerStep(false, 1000, 500, &px, &py);
        inputEndFrame(), inputEndFrame();
        const bool lapsed = mouseHookForTest(WM_MOUSEMOVE, &m, over, held) == 0;
        expect(moveEaten && freeThrough && clickEaten && stepped && offDrops && lapsed,
               "mouse: VH_BLOCK_MOUSE_POINTER keeps moves of a held cursor from the game and moves the pointer by them; a free cursor's moves reach the game");
    }
    {
        const int kind = getPadKind();  // 0 on a machine with no pad, else the kind seen last
        expect(kind >= 0 && kind <= VH_PAD_OTHER, "getPadKind is 0 or a VH_PAD_ kind");
    }
    std::thread([] { blockGameKey(VK_UP); }).join();
    inputEndFrame();
    expect(!game(VK_UP), "a block asked from another thread holds for the frame");
    inputEndFrame();
    // keyToText (the console's typing), in this machine's layout: what a letter or digit types is checked only under
    // US English (AZERTY's 7 types an e with a grave, a Cyrillic layout's A another letter).
    if (LOWORD(GetKeyboardLayout(0)) == 0x0409) {
        expect(typed(&upHeld, 'A') == "1:a" && typed(&shiftHeld, 'A') == "1:A" && typed(&upHeld, '7') == "1:7",
               "keyToText: a key types its character, with Shift its capital");
        expect(typed(&upHeld, 'A', 1) == "1:" && keyToText('A', nullptr, 0) == 1,
               "keyToText: the text is cut to the buffer, the length is whole");
    } else {
        printf("skip  keyToText letters and digits: the keyboard layout is not US English\n");
    }
    expect(typed(&upHeld, VK_F1) == "0:" && typed(&upHeld, VK_RETURN) == "0:" && typed(&ctrlHeld, 'C') == "0:" &&
               typed(&upHeld, VK_GAMEPAD_A) == "0:",
           "keyToText: F1, Enter, Ctrl+C and a pad button type nothing");
    expect(typed(&upHeld, 300, 8) == "0:", "keyToText: a VK above 255 types nothing");
    char cut[8];
    copyUtf8(cut, 2, "\xC3\xA9");  // é: two bytes, room for one
    bool whole = !cut[0];
    copyUtf8(cut, 3, "\xC3\xA9");
    whole = whole && !strcmp(cut, "\xC3\xA9");
    copyUtf8(cut, 4, "a\xE4\xB8\xAD");  // a and a three-byte Chinese character, room for three bytes
    whole = whole && !strcmp(cut, "a");
    expect(whole, "keyToText's cut: never half a UTF-8 character");
}

ULONGLONG g_padNow, g_padAsked[XUSER_MAX_COUNT], g_padGap;
int g_padFrameAsks;
DWORD WINAPI noPad(DWORD slot, _XINPUT_STATE*) {
    g_padFrameAsks++;
    if (g_padAsked[slot]) g_padGap = (std::max)(g_padGap, g_padNow - g_padAsked[slot]);
    g_padAsked[slot] = g_padNow;
    return ERROR_DEVICE_NOT_CONNECTED;
}

// Issue #57: with no pad plugged in, the empty slots are asked one per frame at most (each costs about a
// millisecond), and each is still asked often enough that a pad plugged in is seen within 3.5 s.
void padSpreadTests() {
    auto old = inputPadSourceForTest(&noPad);
    const ULONGLONG start = GetTickCount64() + 10000, frame = 33;  // past any retry time a real poll left behind
    int worst = 0, frames = 0;
    for (g_padNow = start; g_padNow < start + 10000; g_padNow += frame, frames++) {
        g_padFrameAsks = 0;
        inputPadPollForTest(g_padNow);
        if (frames) worst = (std::max)(worst, g_padFrameAsks);
    }
    inputPadSourceForTest(old);
    bool all = true;
    for (ULONGLONG at : g_padAsked) all = all && at + 3500 + frame > g_padNow;
    expect(worst == 1, "pads: after the first frame no frame asks more than one empty slot");
    expect(all && g_padGap <= 3500 + frame, "pads: each empty slot is asked again within 3.5 s");
}

// ViceHook.ini with [keys] console_key and reload_key by key name and [debug] perf_log,
// read as start() reads it, from a folder of its own; then what setHookKey writes, read back.
void hookIniTests() {
    OnScriptThread here;
    bool names = true;
    for (int vk = 1; vk < 255; vk++)
        if (keyFromText(keyIniText(vk)) != vk) names = false, printf("  vk 0x%02X -> %s\n", vk, keyIniText(vk).c_str());
    expect(names, "ViceHook.ini: every key, as setHookKey writes it, reads back as that key");
    expect(keyFromText(" insert\r") == VK_INSERT && keyFromText("PAGE DOWN") == VK_NEXT && keyFromText("num 5") == VK_NUMPAD5 &&
               keyFromText("0x2D") == VK_INSERT && keyFromText("0") == 0 && keyFromText("0x30") == '0' &&
               keyFromText("none") == 0 && keyFromText("Off") == 0 && keyFromText("") == 0 && keyFromText("banana") == -1 &&
               keyFromText("0x1FF") == -1,
           "ViceHook.ini: key names in any case, 0xNN, none, off or 0 (no key); anything else is "
           "not a key");
    g_dir = scratch(L"vh-initest");
    CreateDirectoryW(g_dir.c_str(), nullptr);
    auto start = [](const std::string& text) {  // the file, then a start with the defaults reading it
        if (FILE* f = _wfopen(hookIniPath().c_str(), L"wb")) fwrite(text.data(), 1, text.size(), f), fclose(f);
        g_hookKeys[VH_KEY_CONSOLE] = VK_OEM_3, g_hookKeys[VH_KEY_RELOAD] = VK_INSERT, g_perfLog = false;
        loadHookKeys();
        loadDebug();
    };
    start("[keys]\r\nconsole_key=F12\r\nreload_key=Page Down\r\n[debug]\r\nperf_log=1\r\n");
    expect(getHookKey(VH_KEY_CONSOLE) == VK_F12 && getHookKey(VH_KEY_RELOAD) == VK_NEXT && g_perfLog && getHookKey(2) == -1,
           "ViceHook.ini: both keys and perf_log read");
    start("[keys]\r\nconsole_key=banana\r\nreload_key=`\r\n");
    expect(getHookKey(VH_KEY_CONSOLE) == VK_OEM_3 && getHookKey(VH_KEY_RELOAD) == 0 && !g_perfLog,
           "ViceHook.ini: a key it doesn't know keeps the default, and a key both name stays the console's");
    start("\xEF\xBB\xBF; ViceHook.ini\r\n[keys]\r\nreload_key=F7\r\n");
    expect(getHookKey(VH_KEY_RELOAD) == VK_F7,
           "ViceHook.ini: saved with a UTF-8 BOM, its keys are read when a comment line comes first");
    start("");
    expect(setHookKey(VH_KEY_RELOAD, '0') && !setHookKey(VH_KEY_CONSOLE, '0') && !setHookKey(VH_KEY_RELOAD, VK_LBUTTON) &&
               !setHookKey(VH_KEY_RELOAD, VK_GAMEPAD_A) && !setHookKey(2, VK_F5) && setHookKey(VH_KEY_CONSOLE, 0),
           "setHookKey: a keyboard key or none; not a mouse or pad button, nor the other one's key");
    std::string text;
    if (FILE* f = _wfopen(hookIniPath().c_str(), L"rb")) {
        char b[256];
        text.assign(b, fread(b, 1, sizeof(b), f));
        fclose(f);
    }
    bool wrote = text.find("reload_key=0x30\r\n") != std::string::npos && text.find("console_key=none\r\n") != std::string::npos;
    if (!wrote) printf("  ViceHook.ini holds: %s\n", text.c_str());
    start(text);
    expect(wrote && getHookKey(VH_KEY_RELOAD) == '0' && getHookKey(VH_KEY_CONSOLE) == 0,
           "setHookKey: written to ViceHook.ini as reload_key=0x30 (the 0 key), console_key=none, and read back at the next "
           "start");
    DeleteFileW(hookIniPath().c_str());
    RemoveDirectoryW(g_dir.c_str());
    g_hookKeys[VH_KEY_CONSOLE] = VK_OEM_3, g_hookKeys[VH_KEY_RELOAD] = VK_INSERT, g_perfLog = false;
}

}  // namespace

void buildTests() {
    auto pdb = [](const char* p) { return isGamePdbName(p, strlen(p)); };
    expect(pdb("D:\\b\\game_scarlett_master.pdb") && pdb("game_win64_master.pdb") && pdb("/x/GAME_PROSPERO_MASTER.PDB"),
           "the game's PDB name is known for any platform (Xbox, a PC build, any case or separator)");
    expect(!pdb("game__master.pdb") && !pdb("victory.pdb") && !pdb("x\\mygame_win64_master.pdb") &&
               !pdb("game_win64_master.pdb.bak"),
           "other PDB names are not taken for the game");
    g_build = 1794606036;
    expect(knownBuild() && std::string(knownBuild()->name) == "Xbox Series 1.0.2.1" && storyLayoutKnown(),
           "Xbox Series 1.0.2.1 is a known build with the story tools");
    char name[64] = "x";
    expect(getGameBuildName(name, sizeof(name)) == 19 && std::string(name) == "Xbox Series 1.0.2.1", name);
    g_build = 1;
    expect(!knownBuild() && !storyLayoutKnown() && getGameBuildName(name, sizeof(name)) == 0 && !name[0],
           "an unknown build: no name, no story tools");
    VhFlow fl{1, 1, 1, 1};
    expect(!getFlowState(&fl) && !fl.running && !fl.ticking && !fl.busy && !fl.activeNodes && !getFlowState(nullptr) &&
               getFlowActiveNodes(nullptr, 0) == -1 && !setFlowRunning(TRUE) && !setFlowRunning(FALSE),
           "an unknown build: the flow exports say they can't read it (FALSE, all zero, -1)");
    HMODULE self = g_self;
    g_self = GetModuleHandleW(nullptr);  // this exe exports ViceHook's functions as well
    g_build = 1794606036;
    expect(getHookFeature("getHookVersion") == 1 && getHookFeature("noSuchExport") == -1 && getHookFeature("") == -1 &&
               getHookFeature(nullptr) == -1,
           "getHookFeature: 1 for an export that needs nothing more, -1 for a name that is not an export");
    expect(getHookFeature("spawnPed") == 0 && getHookFeature("addStoryCash") == 0,
           "getHookFeature: 0 for spawning and story cash while their engine functions are not found");
    expect(getHookFeature("itemCount") == 1 && itemCount(Ped{}, 0x279FB9DF) == -1,
           "itemCount: there on a known build; -1 for no ped, with no native called");
    auto set = [&](EnginePattern p, bool on) {  // patterns.cpp's results are read-only outside it
        const_cast<PatternResult&>(pattern(p)).at = on ? reinterpret_cast<uint8_t*>(&self) : nullptr;
    };
    {
        // shops' item lists against a made-up catalogue: two shop records, the gun counter's with two pairs
        static uint32_t gunList[4] = {0x01B42DD9, 0x5E35092A, 0x3FD1CE52, 0x11A918CA}, otherList[2] = {0x8788AFD2, 0x1234};
        static uint8_t recs[48] = {}, mgr[0x40] = {}, *mgrPtr = mgr;
        auto put = [](uint8_t* at, auto v) { memcpy(at, &v, sizeof(v)); };
        put(recs, 0x10u), put(recs + 8, otherList), put(recs + 0x10, uint16_t{1});
        put(recs + 24, 0x15812A9Bu), put(recs + 32, gunList), put(recs + 40, uint16_t{2});
        put(mgr + 0x20, recs), put(mgr + 0x28, uint16_t{2});
        const_cast<PatternResult&>(pattern(P_SHOP_CATALOG)).at = reinterpret_cast<uint8_t*>(&mgrPtr);
        expect(shopItemAdd(0x15812A9B, 0xF591E1D5, 0x11A918CA) == FALSE && shopItems(0x15812A9B, nullptr, 0) == -1,
               "shopItemAdd, shopItems: refused off the script thread");
        OnScriptThread on;
        uint32_t got[8] = {};
        const int before = shopItems(0x15812A9B, got, 4);
        expect(before == 2 && got[0] == 0x01B42DD9 && got[3] == 0x11A918CA && shopItems(0xBAD, got, 4) == -1,
               "shopItems: a shop's (item, category) pairs; -1 for a shop the catalogue hasn't");
        const bool added = shopItemAdd(0x15812A9B, 0xF591E1D5, 0x11A918CA) && shopItemAdd(0x15812A9B, 0xF591E1D5, 0x11A918CA);
        const int after = shopItems(0x15812A9B, got, 4);
        uint32_t* now = nullptr;
        memcpy(&now, recs + 32, 8);
        expect(added && after == 3 && got[4] == 0xF591E1D5 && got[5] == 0x11A918CA && now != gunList && gunList[2] == 0x3FD1CE52,
               "shopItemAdd: the pair is in the list once (added twice), in a list of ViceHook's own; the game's untouched");
        expect(shopItemRemove(0x15812A9B, 0x01B42DD9, 0) && shopItems(0x15812A9B, got, 4) == 2 && got[0] == 0x3FD1CE52 &&
                   !shopItemRemove(0x15812A9B, 0x01B42DD9, 0) && !shopItemAdd(0xBAD, 1, 2),
               "shopItemRemove: under any category with 0; FALSE when it isn't there, or for no such shop");
        shopItemsDrop();
        memcpy(&now, recs + 32, 8);
        expect(now == gunList && shopItems(0x15812A9B, got, 4) == 2 && got[0] == 0x01B42DD9, "shopItemsDrop (a reload): the game's list back");
        const_cast<PatternResult&>(pattern(P_SHOP_CATALOG)).at = nullptr;
    }
    {
        // single time-cycle variables against a made-up table (3 rows), manager and push function
        static uint8_t rows[24 * 3] = {}, manager[0x2480 + 16] = {}, *table = rows;
        static std::vector<std::vector<float>> pushed;  // each push: place, value, second value of each row
        static int prio = 0;
        for (int i = 0; i < 3; i++) memcpy(rows + i * 24, &i, 4);
        const uint32_t names[] = {0x87B26548, 0xE23A8279, 0x8843F21C};  // light_dir_mult, postfx_exposure, sky_moon_col_r
        for (int i = 0; i < 3; i++) memcpy(rows + i * 24 + 4, &names[i], 4);
        reinterpret_cast<float*>(manager + 0x2480)[1] = 0.25f;
        struct Push { static void call(void* mod, float strength, int p) {
            const int n = *reinterpret_cast<int32_t*>(static_cast<uint8_t*>(mod) + 4);
            const float* r = *reinterpret_cast<float**>(static_cast<uint8_t*>(mod) + 8);
            std::vector<float> v;
            for (int k = 0; k < n * 3; k++) v.push_back(k % 3 ? r[k] : static_cast<float>(reinterpret_cast<const int32_t*>(r)[k]));
            v.push_back(strength), pushed.push_back(v), prio = p;
        } };
        auto at = [](EnginePattern p, void* where) { const_cast<PatternResult&>(pattern(p)).at = static_cast<uint8_t*>(where); };
        float got = -1;
        expect(!timecycleVarGet(names[1], &got) && !timecycleVarSet(names[1], 1.f), "timecycleVar: FALSE while the patterns are missing");
        at(P_TC_VARS, &table), at(P_TC_MANAGER, manager), at(P_TC_PUSH, reinterpret_cast<void*>(&Push::call));
        expect(timecycleVarGet(names[1], &got) && got == 0.25f && !timecycleVarGet(0x12345678u, &got),
               "timecycleVarGet: this frame's value by the variable's place; FALSE for a name the table hasn't");
        timecycleTick();
        expect(pushed.empty(), "timecycleTick: nothing listed while nothing is set");
        expect(timecycleVarSet(names[1], -3.f) && timecycleVarSet(names[2], 0.5f) && timecycleVarSet(names[1], -2.f) &&
                   !timecycleVarSet(0x12345678u, 1.f), "timecycleVarSet: TRUE for known names, a second set replaces the first");
        timecycleTick();
        expect(pushed.size() == 1 && pushed[0] == std::vector<float>{1, -2.f, -2.f, 2, 0.5f, 0.5f, 1.f} && prio == -1,
               "timecycleTick: one modifier, a row per set variable (place, the value twice), strength 1");
        timecycleVarClear(names[1]), timecycleTick();
        expect(pushed.size() == 2 && pushed[1] == std::vector<float>{2, 0.5f, 0.5f, 1.f}, "timecycleVarClear: that variable only");
        timecycleVarsDrop(), timecycleTick();
        expect(pushed.size() == 2, "timecycleVarsDrop (a reload): none listed after");
        for (EnginePattern p : {P_TC_VARS, P_TC_MANAGER, P_TC_PUSH}) at(p, nullptr);
    }
    set(P_PIN, true), set(P_UNPIN, true);
    bool spawn = getHookFeature("spawnVehicle") == 1;
    set(P_NEWOBJ, true), set(P_YOUNG_SPACE, true);
    const bool phone = getHookFeature("phoneAppAdd") == 1;
    g_build = 1;
    for (EnginePattern p : {P_SCRIPT_CALL, P_YOUNG_SPACE, P_OLD_SPACE}) set(p, true);
    expect(getHookFeature("itemCount") == 0 && itemCount(Ped{1, 1}, 0x279FB9DF) == -1, "itemCount: 0 and -1 on an unknown build");
    expect(getHookFeature("itemAwardGrant") == 0 && itemAwardGrant(0xA7328FCC) == 0, "itemAwardGrant: off on an unknown build, and 0 off the script thread");
    expect(streamFiles(0, nullptr, 0) == -1 && streamFiles(VH_STREAM_CLIP_DICTIONARY, nullptr, 0) == -1, "streamFiles: -1 without vicerpf_mods.dll");
    expect(spawn && getHookFeature("getFlowState") == 0,
           "getHookFeature: spawning once pin and unpin are found; the flow not on a build whose programs are unknown");
    expect(phone && getHookFeature("spawnVehicle") == 0 && getHookFeature("giveWeapon") == 0 &&
               getHookFeature("phoneAppAdd") == 0 && !phoneAppAdd(0x1234, 0),
           "an unknown build: spawning, giving a weapon and phone tiles are off with every pattern found (their layouts "
           "were read from 1.0.2.1)");
    for (int p = 0; p < P_COUNT; p++) set(EnginePattern(p), false);
    g_self = self;
    g_build = 0;
    {  // a made-up remap: an id that moved binds under its old id; one this build still has, or one gone, does not
        auto saved = g_natives;
        int a, b, c;
        g_natives = {{0x20, &a}, {0x30, &b}, {0x40, &c}};
        const NativeRemap remap[] = {{0x10, 0x20}, {0x30, 0x40}, {0x50, 0x60}};
        const size_t n = applyNativeRemap(remap, 3);
        expect(n == 1 && nativeHandler(0x10) == &a && nativeHandler(0x30) == &b && !nativeHandler(0x50) &&
                   nativeHandler(0x20) == &a,
               "native remap: a moved id binds under its old id; a kept one keeps its own handler; a gone one stays unbound");
        g_natives = saved;
    }
    {  // the natives' lock after a fault: a made-up lock of the game's shape (owner id in the top half, count at +0x10)
        alignas(8) static uint8_t lock[0x20];
        auto set = [](uint32_t owner, uint32_t count) {
            *reinterpret_cast<uint64_t*>(lock) = static_cast<uint64_t>(owner) << 32 | 1;
            *reinterpret_cast<uint32_t*>(lock + 0x10) = count;
        };
        auto unlock = [](uint8_t* l) {  // as the game's: one hold less, and free (owner -1) at none
            if (--*reinterpret_cast<uint32_t*>(l + 0x10) == 0) *reinterpret_cast<uint64_t*>(l) = 0xFFFFFFFF00000000ull;
        };
        set(7, 2);
        const int freed = nativeLockReleaseWith(lock, 0x10, 7, 0, unlock);
        const bool free = *reinterpret_cast<uint64_t*>(lock) >> 32 == 0xFFFFFFFF;
        set(7, 3);
        const int kept = nativeLockReleaseWith(lock, 0x10, 7, 1, unlock);
        const uint32_t left = *reinterpret_cast<uint32_t*>(lock + 0x10);
        set(9, 2);
        const int other = nativeLockReleaseWith(lock, 0x10, 7, 0, unlock);
        expect(freed == 2 && free && kept == 2 && left == 1 && other == 0,
               "natives' lock after a fault: this thread's new holds are given back, its earlier one kept, another's never");
    }
    {  // vicerpf's chunks.json (texture encode), as it writes it
        const std::string json = "{\n  \"chunks\": [\n    {\n      \"codec\": \"zlib\",\n      \"file\": \"140994560.bin\",\n"
                                 "      \"levels\": [\n        3,\n        4\n      ],\n      \"offset\": 140994560,\n      \"size\": 131072,\n"
                                 "      \"start\": 0,\n      \"stored\": 87269,\n      \"word\": 2007\n    },\n    {\n      \"codec\": \"bcpack\",\n"
                                 "      \"file\": \"141081856.bin\",\n      \"levels\": [\n        2\n      ],\n      \"offset\": 141081856,\n"
                                 "      \"size\": 262144,\n      \"start\": 131072,\n      \"stored\": 258762,\n      \"word\": 2008\n    }\n  ],\n"
                                 "  \"key\": \"b779c132fe254f7d\"\n}\n";
        auto c = textureChunksParse(json);
        expect(c.size() == 2 && c[0].offset == 140994560 && c[0].stored == 87269 && c[0].size == 131072 && c[0].file == "140994560.bin" &&
                   c[1].offset == 141081856 && c[1].stored == 258762 && c[1].size == 262144 && c[1].file == "141081856.bin" &&
                   textureChunksParse("{}").empty(),
               "texture chunks: each piece's offset, stored size, size and file read from vicerpf's chunks.json");
    }
    {  // texture swaps: a read of a swapped piece is handed on as a memory read of the swap's bytes, nothing else is
        struct Req { uint64_t options; void* dest; uint64_t page; uint32_t destSize; const void* source; uint64_t offset;
                     uint32_t sourceSize, mid; uint64_t tag; const char* name; };
        static_assert(sizeof(Req) == 0x48, "the game's read request");
        const HMODULE owner = reinterpret_cast<HMODULE>(0x1234);
        std::vector<uint8_t> ours(8192, 0x5A);
        const int id = textureSwapAddFor(owner, "ttdb_vehicles_loose_1_1.ttpf", 0x1ff83900, 3108, 8192, ours.data());
        uint8_t dest[16];
        Req zlib{1, dest, 0, 8192, reinterpret_cast<void*>(0x9999), 0x1ff83900, 3108, 0, 0, nullptr}, copy{};
        auto got = static_cast<const Req*>(textureSwapForTest(&zlib, &copy));
        const bool swapped = got == &copy && got->options == (1ull << 22) && got->dest == dest && got->destSize == 8192 &&
                             got->sourceSize == 8192 && got->offset == 0 && static_cast<const uint8_t*>(got->source)[8191] == 0x5A;
        Req other = zlib;
        other.destSize = 4096;
        const bool otherKept = textureSwapForTest(&other, &copy) == &other;
        Req page = zlib;
        page.options |= 1ull << 21;
        const bool pageKept = textureSwapForTest(&page, &copy) == &page;
        textureFileForTest(reinterpret_cast<void*>(0x9999), "h:\\game\\data\\ttdb\\vehicles\\ttdb_vehicles_loose_1_1.ttpf");
        textureFileForTest(reinterpret_cast<void*>(0x8888), "h:\\game\\data\\ttdb\\maps\\ttdb_maps_1_1.ttpf");
        const bool knownFile = textureSwapForTest(&zlib, &copy) == &copy;
        Req elsewhere = zlib;
        elsewhere.source = reinterpret_cast<void*>(0x8888);
        const bool otherFileKept = textureSwapForTest(&elsewhere, &copy) == &elsewhere;
        texturesDrop(owner);
        const bool dropped = textureSwapForTest(&zlib, &copy) == &zlib;
        expect(id > 0 && swapped && otherKept && pageKept && knownFile && otherFileKept && dropped,
               "texture swap: a matching read becomes a memory read of ours into the same place; another size, a page "
               "destination, the same piece of another store file and a dropped plugin's swap leave the read alone");
    }
    {  // padPress: slot 0 reads as a pad with the buttons down for the time given, even with no pad there
        auto none = [](DWORD, XINPUT_STATE*) -> DWORD { return ERROR_DEVICE_NOT_CONNECTED; };
        DWORD(WINAPI * noneW)(DWORD, XINPUT_STATE*) = none;
        XINPUT_STATE s{};
        const DWORD before = inputPadHookForTest(0, &s, reinterpret_cast<void*>(noneW));
        padPress(XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_DOWN, 300);
        const DWORD during = inputPadHookForTest(0, &s, reinterpret_cast<void*>(noneW));
        const WORD buttons = s.Gamepad.wButtons;
        XINPUT_STATE s1{};
        const DWORD other = inputPadHookForTest(1, &s1, reinterpret_cast<void*>(noneW));
        Sleep(400);
        XINPUT_STATE s2{};
        const DWORD after = inputPadHookForTest(0, &s2, reinterpret_cast<void*>(noneW));
        expect(before == ERROR_DEVICE_NOT_CONNECTED && during == ERROR_SUCCESS &&
                   buttons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_DOWN) && other == ERROR_DEVICE_NOT_CONNECTED &&
                   after == ERROR_SUCCESS && s2.Gamepad.wButtons == 0,
               "pad press: slot 0 reads A and down for 300 ms with no pad there, then a pad with nothing pressed (so the "
               "layer keeps polling it); other slots never");
        padPressSay();
        std::vector<std::pair<uint64_t, std::string>> said;
        logHistory(0, &said);
        bool readOnce = false;
        for (auto& l : said) readOnce |= l.second.find("pad press over: the layer read XInput slot 0 1 times and SDL buttons 0 times") != std::string::npos;
        expect(readOnce, "pad press: once over, the log says how often the layer read the pad meanwhile (once here)");
        std::string said2;
        bool ok2 = false;
        expect(consolePress("pad LT RT 200", &said2, &ok2) && ok2, "pad LT RT: answered");
        XINPUT_STATE st{};
        inputPadHookForTest(0, &st, reinterpret_cast<void*>(noneW));
        expect(st.Gamepad.bLeftTrigger == 255 && st.Gamepad.bRightTrigger == 255 && st.Gamepad.wButtons == 0,
               "pad LT RT: both triggers read fully down, and no button with them");
        Sleep(300);
        padPressSay();
        // sticks: LX=-1 full left, LY=0.5 half up, with RT; a bad value is refused
        expect(consolePress("pad LX=-1 LY=0.5 RT 200", &said2, &ok2) && ok2, "pad LX= LY= RT: answered");
        XINPUT_STATE sx{};
        const DWORD stick = inputPadHookForTest(0, &sx, reinterpret_cast<void*>(noneW));
        expect(stick == ERROR_SUCCESS && sx.Gamepad.sThumbLX == -32768 && sx.Gamepad.sThumbLY == 16383 && sx.Gamepad.sThumbRX == 0 &&
                   sx.Gamepad.bRightTrigger == 255 && sx.Gamepad.wButtons == 0,
               "pad LX=-1 LY=0.5 RT: the left stick reads full left and half up, the throttle down, no button");
        Sleep(300);
        padPressSay();
        XINPUT_STATE sy{};
        inputPadHookForTest(0, &sy, reinterpret_cast<void*>(noneW));
        bool okBad = true;
        consolePress("pad LX=2", &said2, &okBad);
        expect(sy.Gamepad.sThumbLX == 0 && !okBad && said2.find("-1 to 1") != std::string::npos,
               "pad sticks: back at rest once the time is up, and LX=2 is refused");
        std::string view;
        bool viewOk = false;
        const bool viewAnswered = consolePress("view", &view, &viewOk);  // before the message is built from VIEW
        expect(viewAnswered && viewOk && view.rfind("view: ", 0) == 0,
               ("view: answered on the pipe's own thread, one line saying whether pads reach the game (" + view + ")").c_str());
        expect(consolePress("pad connect", &said2, &ok2) && ok2 && said2.find("connected pad") != std::string::npos,
               "pad CONNECT: answered, slot 0 a connected pad from then on");
        keyPress(VK_F4, 200);
        const bool held = keyPressedNow(VK_F4) && !keyPressedNow(VK_F5) && padPressedNow() == 0;
        Sleep(300);
        expect(held && !keyPressedNow(VK_F4) && !keyPressedNow(0) && !keyPressedNow(300),
               "key press: F4 reads as down for 200 ms, then not; other keys never");
        keyPress(VK_F6, 50);
        Sleep(120);  // the press is over before any poll looked
        const bool late = keyPressedPoll(VK_F6), then = keyPressedPoll(VK_F6);
        expect(late && !then, "key press: one no poll saw in time reads as down to the next poll once, then up");
    }
    expect(!antiCheatLoaded(), "no anti-cheat module in this process");
    char want[64];  // this file's defaults: not a release, no commit
    snprintf(want, sizeof(want), "%d.%d.%d dev unknown", kHookVersion >> 16, (kHookVersion >> 8) & 0xFF,
             kHookVersion & 0xFF);
    expect(getHookBuild(name, sizeof(name)) == static_cast<int>(strlen(want)) && strcmp(name, want) == 0, name);
}

// What loadPlugins says a plugin that fails with Windows error 127 needs: hookImports on SpawnLab.asi, built beside
// this exe, against the ViceHook.dll built with it, mapped as an image resource (nothing in either runs). It imports
// some functions from it, and none is missing; against kernel32.dll every one is, each named. ViceMenu.asi delay-loads
// ViceHook.dll, so nothing in its import table can fail its load.
void importTests() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe, wcsrchr(exe, L'\\') + 1);
    HMODULE vh = LoadLibraryExW((dir + L"ViceHook.dll").c_str(), nullptr,
                                LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!vh) {
        printf("skip plugin imports: no ViceHook.dll beside this exe\n");
        return;
    }
    auto host = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(vh) & ~uintptr_t(3));
    auto other = reinterpret_cast<uint8_t*>(GetModuleHandleW(L"kernel32.dll"));
    char none[64];
    expect(hookImports((dir + L"ViceMenu.asi").c_str(), host, none, sizeof(none)) == 0,
           "ViceMenu.asi delay-loads ViceHook.dll: its import table names nothing from it");
    int total = 0;
    for (const wchar_t* asi : {L"SpawnLab.asi"}) {
        char missing[4096], all[4096], what[160];
        int n = hookImports((dir + asi).c_str(), host, missing, sizeof(missing));
        int again = hookImports((dir + asi).c_str(), other, all, sizeof(all));
        int named = *all ? 1 + static_cast<int>(std::count(all, all + strlen(all), ',')) : 0;
        snprintf(what, sizeof(what), "%ls imports %d functions from ViceHook.dll, missing: %s; against kernel32.dll: %d",
                 asi, n, *missing ? missing : "none", named);
        expect(n >= 0 && !*missing && again == n && named == n, what);
        total += n;
    }
    expect(total > 0, "SpawnLab.asi imports from ViceHook.dll");
    FreeLibrary(vh);
}

// Two ViceHooks in one process: copies of the ViceHook.dll built beside this exe, loaded for real. A renamed copy loads
// first, before any ViceHook.dll, so only its name keeps it off. The first ViceHook.dll then runs (its start thread
// waits for a game that never comes), and one from another folder stays off and says so in the first one's log, with
// the plugin beside it that doesn't load. Each off copy has a log of its own. This exe, standing in for a running copy,
// warns about each copy once. It runs last: the copies stay loaded until the process ends.
void twoCopiesTests() {
    const auto npos = std::wstring::npos;
    g_self = GetModuleHandleW(nullptr);  // this exe exports ViceHook's functions as well
    expect(warnOtherHooks() == 0, "no other ViceHook in this process");
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring built = std::wstring(exe).substr(0, std::wstring(exe).rfind(L'\\')) + L"\\ViceHook.dll";
    std::wstring dir = scratch(L"vh-twocopies");
    const std::wstring dlls[] = {dir + L"\\ViceHook.dll", dir + L"\\ViceHook - Copy.dll", dir + L"\\bin\\ViceHook.dll"};
    const std::wstring logs[] = {dir + L"\\ViceHook.log", dir + L"\\ViceHook - Copy.log",
                                 dir + L"\\bin\\ViceHook.dll.log"};  // an off copy's log is never a ViceHook.log
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW((dir + L"\\bin").c_str(), nullptr);
    if (FILE* f = _wfopen((dir + L"\\bin\\Other.asi").c_str(), L"wb")) fclose(f);  // only its name is read
    for (int i = 0; i < 3; i++) {
        DeleteFileW(logs[i].c_str());  // so an earlier run's log can't pass for this one's
        if (!CopyFileW(built.c_str(), dlls[i].c_str(), FALSE)) {
            printf("skip two ViceHooks in one process: %ls not copied (error %lu)\n", built.c_str(), GetLastError());
            return;
        }
    }
    HMODULE h[3];
    for (int i : {1, 0, 2}) h[i] = LoadLibraryW(dlls[i].c_str());  // the renamed copy first
    auto text = [](const std::wstring& path) {  // the log is UTF-8, as %TEMP% may hold any character
        std::string s;
        if (FILE* f = _wfsopen(path.c_str(), L"r", _SH_DENYNO)) {
            char b[1024];
            while (fgets(b, sizeof(b), f)) s += b;
            fclose(f);
        }
        std::wstring w(s.size(), L'\0');
        w.resize(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(),
                                     static_cast<int>(w.size())));
        return w;
    };
    std::wstring running;
    // The second ViceHook.dll's thread adds two lines to the first one's log, the plugins beside it last. The renamed
    // copy's thread may have looked before the first one loaded, so its line is not expected.
    const std::wstring lost = L"ViceHook does not load the plugins beside it (Other.asi): move them to " + dir + L"\n";
    for (int tries = 0; tries < 60; tries++) {
        running = text(logs[0]);
        if (running.find(lost) != npos) break;
        Sleep(50);
    }
    char build[64] = "";
    if (auto get = h[0] ? reinterpret_cast<int (*)(char*, int)>(GetProcAddress(h[0], "getHookBuild")) : nullptr)
        get(build, sizeof(build));
    std::string head = build;  // "0.9.1 dev 1a2b3c4", and the log's "ViceHook 0.9.1 (dev 1a2b3c4) in <folder>"
    head.insert(head.find(' ') + 1, "(");
    std::wstring firstLine = L"ViceHook " + std::wstring(head.begin(), head.end()) + L") in " + dir + L"\n";
    expect(h[0] && h[1] && h[2] && running.find(firstLine) == 15 && running.find(L"this copy (") == npos,
           "two ViceHooks: the first ViceHook.dll runs, and its log's first line names its build");
    const std::wstring off = L"stays off: plugins use only the first ViceHook loaded as ViceHook.dll (";
    expect(text(logs[1]).find(off + L"none loaded yet)") != npos,
           "two ViceHooks: a renamed copy that loads before any ViceHook.dll stays off, with its own log");
    expect(text(logs[2]).find(off + dlls[0] + L")") != npos,
           "two ViceHooks: a ViceHook.dll from another folder stays off, with its own log");
    expect(running.find(L"bin\\ViceHook.dll, ") != npos,
           "two ViceHooks: the second ViceHook.dll says so in the first one's log");
    expect(running.find(lost) != npos && text(logs[2]).find(lost) != npos,
           "two ViceHooks: both logs name the plugin beside the second one, which doesn't load, and where it goes");
    expect(warnOtherHooks() == 3 && warnOtherHooks() == 0, "two ViceHooks: the scan finds the other three, once each");
}

// The event bus (events.cpp): what eventEmit takes, delivery on eventsTick in order, "*", unsubscribing, a faulting
// handler dropped, a plugin's subscriptions dropped on reload, the queue's limit. No game: eventsTick(false).
std::vector<std::string> g_got;
void onEvent(const char* name, const char* json, void* ctx) {
    g_got.push_back(std::string(static_cast<const char*>(ctx)) + " " + name + " " + json);
}
void onEventFault(const char*, const char*, void*) { *static_cast<volatile int*>(nullptr) = 1; }
void eventTests() {
    HMODULE a = reinterpret_cast<HMODULE>(0x1000), b = reinterpret_cast<HMODULE>(0x2000);
    expect(eventEmit("nobody", "{}") == TRUE, "events: an emit with nobody listening is fine (and kept nowhere)");
    const int one = eventSubscribe(a, "ping", onEvent, const_cast<char*>("a"));
    const int all = eventSubscribe(b, "*", onEvent, const_cast<char*>("b"));
    expect(one > 0 && all > one, "events: subscribe gives ids over 0");
    expect(!eventSubscribe(a, "bad name", onEvent, nullptr) && !eventSubscribe(a, "", onEvent, nullptr) &&
               !eventSubscribe(a, "ok", nullptr, nullptr) && !eventSubscribe(a, std::string(129, 'x').c_str(), onEvent, nullptr),
           "events: a name with a space, an empty or 129-byte name, a null handler are refused");
    expect(eventSubscribe(a, std::string(128, 'x').c_str(), onEvent, nullptr) > 0, "events: a 128-byte name is taken");
    expect(!eventEmit("bad name", "{}") && !eventEmit("ok", "\xFF\xFE") && !eventEmit("ok", std::string(32 * 1024 + 1, ' ').c_str()),
           "events: a bad name, text that isn't UTF-8, a payload over 32 KiB are refused");
    expect(eventEmit("ping", "{\"n\":1}") && eventEmit("pong", nullptr) && eventEmit("ping", std::string(32 * 1024, ' ').c_str()),
           "events: emits queued (a 32 KiB payload is taken)");
    expect(g_got.empty(), "events: nothing is delivered before the tick");
    eventsTick(false);
    expect(g_got.size() == 5 && g_got[0] == "a ping {\"n\":1}" && g_got[1] == "b ping {\"n\":1}" && g_got[2] == "b pong null" &&
               g_got[3].rfind("a ping  ", 0) == 0 && g_got[3].size() == 7 + 32 * 1024,
           "events: delivered at the tick, in order, to the name's and to \"*\" subscribers; null is \"null\"");
    g_got.clear();
    // The mission check searches the heaps: only a subscriber naming a mission event starts it, never "*" alone
    expect(!eventsWantMission(), "events: \"*\" and other names don't start the mission check");
    const int mission = eventSubscribe(a, "mission_ended", onEvent, nullptr);
    expect(eventsWantMission(), "events: a mission_ended subscriber starts the mission check");
    expect(eventUnsubscribe(mission) && !eventsWantMission(), "events: unsubscribed, the mission check stops");
    expect(eventUnsubscribe(one) && !eventUnsubscribe(one), "events: unsubscribe once");
    const int bad = eventSubscribe(a, "ping", onEventFault, nullptr);
    eventEmit("ping", "1"), eventEmit("ping", "2");
    eventsTick(false);
    expect(g_got.size() == 2 && g_got[1] == "b ping 2" && !eventUnsubscribe(bad),
           "events: a handler that faults is unsubscribed, the others go on");
    g_got.clear();
    eventsDrop(b);
    eventEmit("ping", "3");
    eventsTick(false);
    expect(g_got.empty(), "events: a plugin's subscriptions go when it is unloaded");
    eventSubscribe(b, "*", onEvent, const_cast<char*>("b"));
    int taken = 0;
    for (int i = 0; i < 1100; i++) taken += eventEmit("flood", "{}");
    eventsTick(false);
    expect(taken == 1024 && g_got.size() == 1024, "events: at most 1024 wait for one tick, the rest are refused");
    eventsDrop(a), eventsDrop(b);
    g_got.clear();
}

// memRead and memWrite on good and bad memory: nothing crashes, bad ones say FALSE.
// The control pipe: off, nothing listens; on, a client sends console lines and gets one JSON line back for each.
std::string pipeAsk(const wchar_t* name, const std::string& lines, int replies) {
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 100 && h == INVALID_HANDLE_VALUE; i++) {
        h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) Sleep(20);
    }
    if (h == INVALID_HANDLE_VALUE) return "no pipe";
    DWORD n;
    WriteFile(h, lines.data(), static_cast<DWORD>(lines.size()), &n, nullptr);
    std::string got;
    char b[4096];
    while (std::count(got.begin(), got.end(), '\n') < replies && ReadFile(h, b, sizeof(b), &n, nullptr) && n) got.append(b, n);
    CloseHandle(h);
    return got;
}
void pipeTests() {
    const std::wstring pipeName = L"\\\\.\\pipe\\ViceHook-selftest-" + std::to_wstring(GetCurrentProcessId());
    const wchar_t* name = pipeName.c_str();
    expect(pipeAsk(name, "help\n", 1) == "no pipe", "pipe: nothing listens while it is off");
    pipeStart(name);
    std::string got;
    std::thread client([&] { got = pipeAsk(name, "find PLAYER_PED_ID\nfind NO_SUCH_NATIVE_X\nnosuchcommand 1\n", 3); });
    for (int i = 0; i < 300 && got.empty(); i++) pipeRun(), Sleep(10);
    client.join();
    printf("  %s", got.c_str());
    const size_t a = got.find('\n'), b = got.find('\n', a + 1);
    const std::string first = got.substr(0, a), third = b == std::string::npos ? "" : got.substr(b + 1);
    expect(first.rfind("{\"ok\":true,\"lines\":[", 0) == 0 && first.find("PLAYER_PED_ID") != std::string::npos,
           "pipe: a console line in, its output as one JSON line out");
    expect(third.rfind("{\"ok\":false", 0) == 0, "pipe: an unknown command answers ok false");
    // pad and key answer with no tick at all, as when the pause menu holds the scripts
    got = pipeAsk(name, "key F7 300\npad A 300\nkey NOSUCHKEY\n", 3);
    const bool held = keyPressedNow(VK_F7) && (padPressedNow() & XINPUT_GAMEPAD_A);
    printf("  %s", got.c_str());
    expect(held && got.find("{\"ok\":true,\"lines\":[\"key: pressed for 300 ms\"]}\n{\"ok\":true,\"lines\":[\"pad: pressed for 300 ms\"]}\n{\"ok\":false") == 0,
           "pipe: pad and key are answered and pressed with no script tick (the pause menu)");
    // a line for the scripts while none runs (the pause menu) is answered unrun after 10 s, and the pipe still takes pad
    const ULONGLONG t0 = GetTickCount64();
    got = pipeAsk(name, "find PLAYER_PED_ID\npad B 100\n", 2);
    const ULONGLONG took = GetTickCount64() - t0;
    printf("  %s  (%llu ms)\n", got.c_str(), took);
    expect(got.find("{\"ok\":false,\"lines\":[\"not run: no script ran it within 10 s") == 0 &&
               got.find("\n{\"ok\":true,\"lines\":[\"pad: pressed for 100 ms\"]}") != std::string::npos && took >= 9500 && took < 15000,
           "pipe: a line no script takes (the pause menu) is answered unrun after 10 s, and pad still gets through");
    pipeRun();  // nothing left queued from it
}

// where and log, the console lines tools/mcp.py uses (lua needs the game's Lua host: checked in game)
void consoleLineTests() {
    const std::wstring was = g_dir;
    g_dir = scratch(L"vh-logtest");
    CreateDirectoryW(g_dir.c_str(), nullptr);
    if (FILE* f = _wfopen((g_dir + L"\\ViceHook.log").c_str(), L"wb")) {
        fputs("[1] ViceHook started\r\n[2] an apple\r\n[3] a pear\r\n[4] apple pie\r\n[5] the end\r\n", f);
        fclose(f);
    }
    auto text = [](const std::string& line) {
        std::string all;
        for (auto& l : consoleRunCaptured(line)) all += (l.second ? "!" : "") + l.first + "|";
        return all;
    };
    const std::string where = text("where");
    expect(where.find("mods folder: ") == 0 && where.find("vh-logtest|log: ") != std::string::npos &&
               where.find("vh-logtest\\ViceHook.log|") != std::string::npos,
           "console where: the mods folder and the log's path");
    expect(text("log 2") == "[4] apple pie|[5] the end|", "console log 2: the last two lines, oldest first");
    expect(text("log 5 apple") == "[2] an apple|[4] apple pie|", "console log 5 apple: only the lines with apple");
    expect(text("log apple pie") == "[4] apple pie|", "console log TEXT: the text may hold spaces, N defaults to 20");
    expect(text("log 0").rfind("!log [N", 0) == 0, "console log 0: refused, with what it takes");
    // lua [@MOD] CODE: the payload the Lua host gets (the host itself is checked in game)
    std::string mod, err;
    expect(consoleLuaPayload("lua return 1", 7, &mod, &err) == "{\"id\":7,\"code\":\"return 1\"}" && mod.empty(),
           "console lua CODE: the code as it is, no mod");
    expect(consoleLuaPayload("lua @clock-hud print(x)", 8, &mod, &err) == "{\"id\":8,\"code\":\"print(x)\",\"mod\":\"clock-hud\"}" &&
               mod == "clock-hud",
           "console lua @MOD CODE: the mod's name goes with it");
    expect(consoleLuaPayload("lua @a.b_c b64:cmV0dXJuIDE=", 9, &mod, &err) == "{\"id\":9,\"code\":\"return 1\",\"mod\":\"a.b_c\"}",
           "console lua @MOD b64:...: @MOD comes before the base64");
    expect(consoleLuaPayload("lua @my mod x", 1, &mod, &err).empty() == false && mod == "my",
           "console lua @MOD: the name ends at the first space");
    expect(consoleLuaPayload("lua @bad/name x", 1, &mod, &err).empty() && err.find("MOD is a mod's folder name") != std::string::npos &&
               consoleLuaPayload("lua @", 1, &mod, &err).empty() && consoleLuaPayload("lua @ok", 1, &mod, &err).empty() &&
               err.rfind("lua [@MOD] CODE", 0) == 0,
           "console lua @MOD: a bad name, no name and no code are refused, with why");
    expect(consoleLuaPayload("lua " + std::string(33 * 1024, 'x'), 1, &mod, &err).empty() && err.find("32 KiB") != std::string::npos,
           "console lua: code over 32 KiB is refused");
    // menu: the plugin menu pages as JSON, a page a line
    const int page = menuPageAdd(GetModuleHandleW(nullptr), "Console \"test\"");
    VhMenuItem tog{sizeof(VhMenuItem), VH_ITEM_TOGGLE, "God mode", nullptr, 1}, ch{sizeof(VhMenuItem), VH_ITEM_CHOICE, "Weather", "Sunny\nRain", 1};
    VhMenuItem sl{sizeof(VhMenuItem), VH_ITEM_SLIDER, "Speed", nullptr, 3, 0, 10, 1};
    menuItemAdd(page, &tog), menuItemAdd(page, &ch), menuItemAdd(page, &sl);
    const std::vector<std::string> pages = consoleMenuLines();
    const std::string want = "{\"page\":" + std::to_string(page) + ",\"title\":\"Console \\\"test\\\"\",\"items\":[" +
                             "{\"label\":\"God mode\",\"kind\":\"toggle\",\"value\":1}," +
                             "{\"label\":\"Weather\",\"kind\":\"choice\",\"value\":1,\"options\":\"Sunny\\nRain\"}," +
                             "{\"label\":\"Speed\",\"kind\":\"slider\",\"value\":3,\"min\":0,\"max\":10,\"step\":1}]}";
    expect(page > 0 && !pages.empty() && pages.back() == want, "console menu: a page and its items as one JSON line");
    DeleteFileW((g_dir + L"\\ViceHook.log").c_str());
    RemoveDirectoryW(g_dir.c_str());
    g_dir = was;
}

void memoryTests() {
    int value = 1234, got = 0;
    expect(memRead(&value, &got, sizeof(got)) && got == 1234, "memory: memRead reads a valid address");
    expect(!memRead(nullptr, &got, 4) && !memRead(reinterpret_cast<void*>(0x10), &got, 4), "memory: null and a low address are refused");
    void* freed = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    VirtualFree(freed, 0, MEM_RELEASE);
    expect(!memRead(freed, &got, 4) && !memWrite(freed, &value, 4), "memory: freed memory is refused, read and write");
    auto* two = static_cast<uint8_t*>(VirtualAlloc(nullptr, 8192, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    DWORD old;
    VirtualProtect(two + 4096, 4096, PAGE_NOACCESS, &old);
    expect(memRead(two + 4092, &got, 4) && !memRead(two + 4094, &got, 4), "memory: a read that runs into a no-access page is refused");
    VirtualProtect(two + 4096, 4096, PAGE_READONLY, &old);
    expect(memRead(two + 4096, &got, 4) && !memWrite(two + 4096, &value, 4), "memory: read-only pages are read, not written");
    expect(memWrite(two, &value, 4) && *reinterpret_cast<int*>(two) == 1234, "memory: memWrite writes a writable page");
    expect(!memWrite(reinterpret_cast<void*>(&memoryTests), &value, 4), "memory: code is never written");
    expect(!memRead(two, nullptr, 4) && !memRead(two, &got, 0), "memory: no output buffer or no size is refused");
    VirtualFree(two, 0, MEM_RELEASE);
}

// What build 1.0.2.1 has, for the exe checks and the report.
// The engine patterns' addresses before patterns.cpp replaced them.
const uint32_t kPatternWas[P_COUNT] = {0x381A110, 0x205D410, 0x3DE1F10, 0x7CD470, 0xABCE178, 0xABCE1E8, 0x78B2680, 0x27993D0, 0x11FC930, 0xAB3CD80, 0x2EDE700, 0x11FC840, 0xABB6918, 0xABBE8C8, 0xABBE2E8, 0x2A6520, 0x5897A00, 0x3338D40, 0x44CD584, 0x44BC7A0, 0x44F2520, 0x27F76F0, 0x27F7D40, 0xAB83DC8, 0x237EA50, 0x5A7A130, 0x29E8D30, 0x508D30, 0x7BC6828, 0x37580D0, 0xB85CF0, 0x2EB7360, 0x2EB6CA0, 0x129270, 0xAB7ED20, 0xAB468C0, 0x52A9890, 0xAEB590, 0xABB8E50, 0x526E340, 0x4E258A0, 0x4DA5740, 0x4DA5A80, 0x1A2FED0, 0x4037A10, 0x1CC3750, 0x1293F30,
                                          0xAB5CDF8, 0x19843AC, 0x4FD4560};
// The exe functions flow.cpp calls directly (kScriptCall, kNewObj): int3 padding, then their first 16 bytes.
const struct { uint32_t rva; uint8_t head[16]; const char* what; } kFns[] = {
    {0x3DE1F10, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B},
     "script_call 0x3DE1F10 starts as in build 1.0.2.1"},
    {0x7CD470, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x5C, 0x24, 0x28, 0x48, 0x89, 0xCE, 0x48},
     "newobj helper 0x7CD470 starts as in build 1.0.2.1"},
};
bool fnAsWas(uint32_t rva, const uint8_t* head, size_t size) {
    return rva + 16 <= size && g_base[rva - 1] == 0xCC && memcmp(g_base + rva, head, 16) == 0;
}
// flow jump's GC check (kTlsHeap, kHeapCollections): the allocator's mov rcx, [r14+0x1470] and the collection's two
// inc qword [rsi+0x3978].
bool heapAsWas(size_t size = SIZE_MAX) {
    const uint8_t heap[] = {0x49, 0x8B, 0x8E, 0x70, 0x14, 0, 0}, count[] = {0x48, 0xFF, 0x86, 0x78, 0x39, 0, 0};
    return 0x5369279 + 7 <= size && memcmp(g_base + 0x5369279, heap, 7) == 0 && memcmp(g_base + 0x3E1B20D, count, 7) == 0 &&
           memcmp(g_base + 0x3E1B347, count, 7) == 0;
}

// selftest.exe --report <exe> [natives.json] [ids.tsv]: what a game exe has that ViceHook needs, against build 1.0.2.1. It reports
// and asserts nothing: the first step for a new build (docs/NEW-BUILD.md, tools/newbuild.ps1). ids.tsv gets each native
// found, "id<TAB>handler offset", for tools/restamp.py.
int report(const wchar_t* exe, const wchar_t* json, const wchar_t* ids) {
    HMODULE m = LoadLibraryExW(exe, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!m) { printf("cannot map %ls (error %lu)\n", exe, GetLastError()); return 2; }
    g_base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(m) & ~uintptr_t{3});  // an image mapping's handle is base + 2
    size_t size = 0;
    if (ntOf(g_base)->Signature == IMAGE_NT_SIGNATURE) size = ntOf(g_base)->OptionalHeader.SizeOfImage;
    g_build = size ? ntOf(g_base)->FileHeader.TimeDateStamp : 0;
    printf("# Build report\n\nexe: %ls\n", exe);
    const BuildInfo* known = knownBuild();
    printf("build stamp: %u (%s)\n", g_build, known ? known->name : "not a build ViceHook knows");
    const bool game = size && namesGamePdb(g_base);
    printf("PDB name: %s\n", game ? "game_scarlett_master.pdb" : "not the game's: ViceHook would not take this module for the game");
    const size_t n = game ? scanNatives() : 0;
    printf("natives found: %zu\n", n);
    if (ids)
        if (FILE* f = _wfopen(ids, L"wb")) {
            for (auto& [id, handler] : g_natives)
                fprintf(f, "0x%016llX\t0x%X\n", static_cast<unsigned long long>(id),
                        static_cast<uint32_t>(static_cast<uint8_t*>(handler) - g_base));
            fclose(f);
        }

    // Natives against the table of 1.0.2.1: by id, the same handler offset, moved, added or gone.
    std::map<uint64_t, std::pair<std::string, uint32_t>> was;
    if (FILE* f = _wfopen(json, L"rb")) {
        std::string text;
        char buf[65536];
        for (size_t got; (got = fread(buf, 1, sizeof(buf), f)) > 0;) text.append(buf, got);
        fclose(f);
        const std::string key = "\": {\"rva\": \"";
        for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1)) {
            const size_t open = text.rfind('"', at - 1);
            const char* p = text.c_str() + at + key.size();
            char* end;
            const uint32_t rva = static_cast<uint32_t>(strtoul(p, &end, 16));
            const char* id = strstr(end, "\"id\": \"");
            if (open == std::string::npos || !id) break;
            was[strtoull(id + 7, nullptr, 16)] = {text.substr(open + 1, at - open - 1), rva};
        }
    }
    if (was.empty()) {
        printf("\nnative table %ls: not read, so no comparison\n", json);
    } else {
        std::vector<std::string> moved, added, gone;
        size_t same = 0;
        char line[160];
        for (auto& [id, handler] : g_natives) {
            const uint32_t rva = static_cast<uint32_t>(static_cast<uint8_t*>(handler) - g_base);
            auto it = was.find(id);
            if (it == was.end()) {
                snprintf(line, sizeof(line), "0x%016llX at +0x%X", static_cast<unsigned long long>(id), rva);
                added.push_back(line);
            } else if (it->second.second == rva) {
                same++;
            } else {
                snprintf(line, sizeof(line), "%s 0x%016llX: +0x%X, was +0x%X", it->second.first.c_str(),
                         static_cast<unsigned long long>(id), rva, it->second.second);
                moved.push_back(line);
            }
        }
        for (auto& [id, e] : was)
            if (!g_natives.count(id)) {
                snprintf(line, sizeof(line), "%s 0x%016llX (was +0x%X)", e.first.c_str(), static_cast<unsigned long long>(id),
                         e.second);
                gone.push_back(line);
            }
        std::sort(moved.begin(), moved.end()), std::sort(added.begin(), added.end()), std::sort(gone.begin(), gone.end());
        printf("\n## Natives against build 1.0.2.1 (%zu in its table)\n\nat the same place: %zu\nmoved: %zu\nnew: %zu\n"
               "not found: %zu\n", was.size(), same, moved.size(), added.size(), gone.size());
        for (auto* list : {&moved, &added, &gone}) {
            const char* what = list == &moved ? "moved" : list == &added ? "new" : "not found";
            for (size_t i = 0; i < list->size() && i < 20; i++) printf("  %s: %s\n", what, (*list)[i].c_str());
            if (list->size() > 20) printf("  %s: and %zu more\n", what, list->size() - 20);
        }
    }

    printf("\n## Engine patterns\n\n");
    if (game) {
        patternsResolve(g_base);
        char pats[256];
        getPatterns(pats, sizeof(pats));
        printf("%s\n", pats);
        for (int i = 0; i < P_COUNT; i++) {
            const PatternResult& r = pattern(static_cast<EnginePattern>(i));
            const unsigned long long at = r.at ? static_cast<unsigned long long>(r.at - g_base) : 0;
            printf("  %s: %d match%s%s", r.name, r.matches, r.matches == 1 ? "" : "es", r.at ? "" : "\n");
            if (r.at) printf(", +0x%llX (%s)\n", at, at == kPatternWas[i] ? "as in 1.0.2.1" : "moved since 1.0.2.1");
        }
    } else {
        printf("not searched: not the game\n");
    }

    printf("\n## Fixed offsets (only right for build 1.0.2.1)\n\n");
    for (auto& fn : kFns)
        printf("  %s: %s\n", fn.what, game && fnAsWas(fn.rva, fn.head, size) ? "yes" : "NO");
    printf("  VM heap at TLS +0x1470 and collections at +0x3978 (flow jump): %s\n", game && heapAsWas(size) ? "yes" : "NO");
    if (game) {
        VehPartsCode d{};
        const char* why = "";
        const bool ok = vehPartsDecode(static_cast<uint8_t*>(nativeHandler(0xF8D9720AB9633C40ull)),
                                       static_cast<uint8_t*>(nativeHandler(0xBAF45734DD937C4Eull)), &d, &why);
        printf("  vehicle parts read from the add-a-part native: %s%s\n", ok ? "yes" : "NO: ", ok ? "" : why);
    }
    printf("  story tools (flow, cash, tasktypes): %s\n",
           storyLayoutKnown() ? "on, this build's script layout is known" : "off until this build gets a row in kBuilds");

    printf("\n## Anti-cheat files beside the exe\n\n");
    std::wstring dir = exe;
    dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
    int found = 0;
    for (const wchar_t* ac : kAntiCheat)
        if (GetFileAttributesW((dir + ac).c_str()) != INVALID_FILE_ATTRIBUTES) printf("  %ls: ViceHook stays off when it loads\n", ac), found++;
    if (!found) printf("none\n");
    return 0;
}

// Sound (audio.cpp): the distance rule, the refusals, and a real play at volume 0 when this machine has a sound device
void audioTests() {
    expect(audioGain(0, 20) == 1 && audioGain(5, 20) == 0.75f && audioGain(10, 20) == 0.5f && audioGain(20, 20) == 0 &&
               audioGain(40, 20) == 0,
           "audio: play_at's volume falls in a straight line to silence at its range");
    char why[128] = "";
    const int none = audioPlay(L"C:\\no\\such\\file.wav", 1, FALSE);
    audioError(why, sizeof(why));
    expect(none == 0 && !strcmp(why, "no such file"), "audio: a file that isn't there gives 0, and audioError says why");
    expect(audioPlay(nullptr, 1, FALSE) == 0 && audioStop(12345) == FALSE && audioVolume(12345, 1) == FALSE &&
               audioPlaying(12345) == -1 && audioState(12345, nullptr, nullptr) == FALSE && audioMove(12345, Vector3{}) == FALSE,
           "audio: no path, and an id that isn't a sound, are refused");
    const std::wstring wav = scratch(L"tone.wav");
    if (FILE* f = _wfopen(wav.c_str(), L"wb")) {  // 0.2 s of 440 Hz, 22,050 Hz mono 16-bit
        std::vector<int16_t> pcm(4410);
        for (size_t i = 0; i < pcm.size(); i++) pcm[i] = static_cast<int16_t>(8000 * sin(6.283185307 * 440 * i / 22050.0));
        const uint32_t data = static_cast<uint32_t>(pcm.size() * 2), riff = 36 + data, fmtLen = 16, rate = 22050, bps = 44100;
        const uint16_t tag = 1, ch = 1, align = 2, bits = 16;
        fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f), fwrite(&fmtLen, 4, 1, f);
        fwrite(&tag, 2, 1, f), fwrite(&ch, 2, 1, f), fwrite(&rate, 4, 1, f), fwrite(&bps, 4, 1, f);
        fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
        fwrite(pcm.data(), 2, pcm.size(), f), fclose(f);
    }
    const Vector3 there{10, 0, 0};
    expect(audioPlayAt(wav.c_str(), there, 0, 1, FALSE) == 0, "audio: audioPlayAt with a range of 0 is refused");
    const int id = audioPlay(wav.c_str(), 0, FALSE);
    if (!id) {  // a CI runner without a sound device
        audioError(why, sizeof(why));
        printf("skip audio: a real play (%s)\n", why);
        DeleteFileW(wav.c_str());
        return;
    }
    uint64_t played = 0;
    float vol = -1;
    for (int i = 0; i < 100 && played == 0; i++) Sleep(20), audioState(id, &played, &vol);
    expect(played > 0 && vol == 0, "audio: a WAV decodes and plays (samples played)");
    for (int i = 0; i < 100 && audioPlaying(id) == 1; i++) Sleep(20);
    expect(audioPlaying(id) == 0, "audio: a sound played once is done after it");
    const int at = audioPlayAt(wav.c_str(), there, 20, 1, TRUE);
    float atVol = -1;
    audioState(at, nullptr, &atVol);
    expect(at > 0 && atVol == 0, "audio: audioPlayAt is silent until the frame places it");
    expect(audioMove(at, Vector3{1, 2, 3}) && !audioMove(id, there), "audio: audioMove moves a sound at a place, not another");
    expect(audioStop(at) && audioPlaying(at) == -1 && audioStop(id), "audio: audioStop stops it");
    DeleteFileW(wav.c_str());
}

// hudPromptFor: a bad text or no button is refused before anything reaches the game (no game here)
void promptTests() {
    expect(hudPromptFor("Yes", 0) == 0 && hudPromptFor(nullptr, 0x3B24C470) == 0 && hudPromptFor("", 0x3B24C470) == 0,
           "hudPromptFor: no button, or no text, is refused");
}

// B26: key claims. Two owners of the same keys conflict, a combo matches in any order, ViceHook's console key is
// known, the page's text lists the claims, and release and a reload's drop take claims away.
void inputOwnerTests() {
    printf("\n## Input owners (B30)\n\n");
    HMODULE kerosene = GetModuleHandleW(L"kernel32.dll"), menu = GetModuleHandleW(L"user32.dll"), other = GetModuleHandleW(L"ntdll.dll");
    char name[64] = "x";
    expect(inputOwnerTop(name, sizeof(name)) == 0 && !name[0] && inputOwnersBlock() == 0 && !inputOwnerWithheld(menu),
           "input owners: none at first: the game has input, nothing blocked or held back");
    const int k = inputOwnerPush(kerosene, "Kerosene", VH_BLOCK_KEYBOARD | VH_BLOCK_MOUSE);
    const int m = inputOwnerPush(menu, "ViceMenu", VH_BLOCK_PAD_NAV);
    expect(k > 0 && m > k && inputOwnerTop(name, sizeof(name)) == m && strcmp(name, "ViceMenu") == 0 && inputOwnerIsTop(m) &&
               !inputOwnerIsTop(k) && inputOwnersBlock() == VH_BLOCK_PAD_NAV,
           "input owners: the last pushed is on top, and the game loses what it asks");
    expect(inputOwnerWithheld(kerosene) && !inputOwnerWithheld(menu) && !inputOwnerWithheld(other) && !inputOwnerWithheld(nullptr),
           "input owners: the owner under it is held back; the top one and a plugin with no owner aren't");
    expect(inputOwnerPop(m) && !inputOwnerPop(m) && inputOwnerIsTop(k) && inputOwnersBlock() == (VH_BLOCK_KEYBOARD | VH_BLOCK_MOUSE) &&
               !inputOwnerWithheld(kerosene),
           "input owners: closing the top hands input back to the one under it (popped twice: FALSE)");
    const int m2 = inputOwnerPush(menu, "ViceMenu", 0), p = inputOwnerPush(menu, "ViceMenu popup", VH_BLOCK_KEYBOARD);
    expect(inputOwnerPop(k) && inputOwnerIsTop(p) && !inputOwnerIsTop(m2) && !inputOwnerWithheld(menu),
           "input owners: one taken out from under the others; a plugin with its popup on top keeps its input (it asks inputOwnerIsTop)");
    expect(inputOwnerPush(menu, "", 0) == 0 && inputOwnerPush(menu, nullptr, 0) == 0 && inputOwnerPush(menu, std::string(101, 'a').c_str(), 0) == 0,
           "input owners: no name, or one over 100 bytes, is refused");
    inputOwnersDrop(menu);
    expect(inputOwnerTop(name, sizeof(name)) == 0, "input owners: an unloaded plugin's owners go");
    int many = 0;
    for (int i = 0; i < 70; i++) many += inputOwnerPush(other, "many", 0) > 0;
    expect(many == 64, "input owners: at most 64");
    inputOwnersDrop(other);
}

void keyClaimTests() {
    printf("\n## Key claims (B26)\n\n");
    HMODULE a = GetModuleHandleW(L"kernel32.dll"), b = GetModuleHandleW(L"user32.dll");
    const int f7[] = {VK_F7}, altP[] = {VK_MENU, 'P'}, pAlt[] = {'P', VK_MENU}, tick[] = {VK_OEM_3}, bad[] = {0x1FF};
    const int one = inputClaim(a, "plugin-a.asi", f7, 1, "spawn a car");
    const int two = inputClaim(b, nullptr, f7, 1, "open my menu");
    char with[300] = "";
    const int n2 = inputConflicts(two, with, sizeof(with));
    printf("  F7 twice: %d conflict(s): %s\n", n2, with);
    expect(one > 0 && two > one && n2 == 1 && strcmp(with, "plugin-a.asi: spawn a car") == 0,
           "key claims: a second owner of F7 conflicts with the first, by name and label");
    const int c1 = inputClaim(a, "lua:patrol", altP, 2, "duty"), c2 = inputClaim(b, "lua:other", pAlt, 2, "other duty");
    const int nc = inputConflicts(c2, with, sizeof(with));
    expect(c1 > 0 && nc == 1 && strstr(with, "lua:patrol: duty"), "key claims: Alt+P and P+Alt are the same combo");
    const int t = inputClaim(a, "plugin-a.asi", tick, 1, "my console");
    const int nt = inputConflicts(t, with, sizeof(with));
    expect(nt == 1 && strcmp(with, "ViceHook: the console") == 0, "key claims: ViceHook's console key is known");
    static char text[8192];
    inputClaimsText(text, sizeof(text));
    printf("%s", text);
    const char* f7head = "F7: spawn a car (plugin-a.asi), also ";
    const char* f7line = strstr(text, f7head);
    expect(f7line && _strnicmp(f7line + strlen(f7head), "user32.dll: open my menu\n", 25) == 0 &&
               strstr(text, "F7: open my menu (") && strstr(text, "), also plugin-a.asi: spawn a car\n") &&
               strstr(text, "Alt+P: duty (lua:patrol)") && strstr(text, "--\n`: the console (ViceHook)\nInsert: reload plugins (ViceHook)\n--\n") &&
               strstr(text, "F10: its menu (larp)\n"),
           "key claims: the page's text has each claim with who else has its keys, ViceHook's keys, then the runners'");
    inputRelease(one);
    expect(inputConflicts(two, with, sizeof(with)) == 0 && inputConflicts(one, with, sizeof(with)) == -1,
           "key claims: a released claim conflicts with nothing and is gone");
    inputClaimsDrop(b);
    expect(inputConflicts(two, nullptr, 0) == -1 && inputConflicts(c2, nullptr, 0) == -1 && inputConflicts(c1, nullptr, 0) == 0,
           "key claims: a reload drops the unloaded module's claims only");
    expect(!inputClaim(a, "x", bad, 1, "bad") && !inputClaim(a, "x", f7, 0, "none") && !inputClaim(a, "x", nullptr, 1, "null"),
           "key claims: a key past 254, no keys and null are refused");
    inputClaimsDrop(a);
}

// A script that doesn't wait: named at 2 s and again at 15 s, once each per run, before the game's own watchdog
void stallTests() {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    int st = 0;
    const std::string early = stallWarning(k, 1500, &st), first = stallWarning(k, 2100, &st), again = stallWarning(k, 9000, &st),
                      second = stallWarning(k, 15500, &st), after = stallWarning(k, 24000, &st);
    printf("  %s\n  %s\n", first.c_str(), second.c_str());
    expect(early.empty() && _strnicmp(first.c_str(), "a script of kernel32.dll has run 2.1 s without waiting", 54) == 0 &&
               again.empty() && second.find("still hasn't waited after 15.5 s") != std::string::npos && after.empty(),
           "a script that doesn't wait is named in the log at 2 s and at 15 s, once each");
}

int wmain(int argc, wchar_t** argv) {
    if (argc >= 3 && wcscmp(argv[1], L"--report") == 0)
        return report(argv[2], argc >= 4 ? argv[3] : L"data\\natives-1794606036.json", argc >= 5 ? argv[4] : nullptr);
    buildTests();
    hookIniTests();
    parserTests();
    offThreadTests();
    tracerTests();
    saveHoldTests();
    inputTests();    padSpreadTests();    cutoffTests();    markerThreadTests();
    eventTests();
    memoryTests();
    pipeTests();
    keyClaimTests();
    inputOwnerTests();
    stallTests();
    consoleLineTests();
    audioTests();
    promptTests();
    // Before any search (or after one that found nothing) every feature that needs an engine pattern is off, and says
    // which pattern.
    expect(patternNeed({P_PIN, P_UNPIN}) == "off: engine pattern pin, unpin not found in this game (see ViceHook.log)",
           "no patterns resolved: spawning and pin are off, with the reason");
    {
        char pats[256];
        getPatterns(pats, sizeof(pats));
        expect(std::string(pats).rfind("0 of 50 engine patterns resolved; not found: pin, unpin, script_call", 0) == 0, pats);
    }
    {  // text labels with the game's text lookup not found: refused, nothing read, nothing hooked
        char text[16] = "x";
        expect(!textLabelSet(0x2226FB22, "Settings") && textLabelGet(0x2226FB22, text, sizeof(text)) == 0 && !text[0] &&
                   textLabelAsked(0x2226FB22) == 0,
               "text labels: off until text_lookup and text_of_label are found");
        expect(!textLabelSet(0, "x") && !textLabelSet(0x2226FB22, nullptr), "text labels: no label 0, no null text");
    }
    {  // W12: a sprite record of the mod's own, from blip_location_bank's: "blips" and its joaat swapped, the vtable kept
        uint8_t rec[0x70] = {};
        const uint64_t blips = 0x6D1CC0F2D54799BBull, mine = 0x1122334455667788ull;
        memcpy(rec, &blips, 8);  // a vtable that happens to hold the same bytes is not touched
        memcpy(rec + 0x10, &blips, 8);
        const uint32_t bank = 0x8A7166BC, tex = 0xCAFEF00D;
        memcpy(rec + 0x1C, &bank, 4);
        int d = 0, t = 0;
        uint64_t v0 = 0, v10 = 0;
        uint32_t v1c = 0;
        const bool ok = spriteRecordRewrite(rec, sizeof(rec), mine, tex, &d, &t);
        memcpy(&v0, rec, 8), memcpy(&v10, rec + 0x10, 8), memcpy(&v1c, rec + 0x1C, 4);
        expect(ok && d == 1 && t == 1 && v0 == blips && v10 == mine && v1c == tex, "W12: the sprite record's dictionary and texture swapped");
        uint8_t two[0x70] = {};
        memcpy(two + 0x10, &blips, 8), memcpy(two + 0x20, &blips, 8), memcpy(two + 0x2C, &bank, 4);
        expect(!spriteRecordRewrite(two, sizeof(two), mine, tex, &d, &t) && d == 2 && t == 1, "W12: a record with \"blips\" twice is refused");
        uint8_t none[0x70] = {};
        expect(!spriteRecordRewrite(none, sizeof(none), mine, tex, &d, &t) && d == 0 && t == 0, "W12: a record without them is refused");
    }
    {  // W21: the handling functions and offsets read out of GET_VEHICLE_ESTIMATED_MAX_SPEED's handler, as build 1.0.2.1 has
       // it (handler +0x4A866B0, body +0x4AABD90; their bytes copied at the same distance apart)
        static const uint8_t handler[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x38, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xce, 0x78, 0x45, 0x48, 0x8d, 0x3d, 0x1a, 0xde, 0x04, 0x06, 0x48, 0x89, 0xf9, 0xe8, 0x72, 0xe4, 0x57, 0xfb, 0x48, 0x8b, 0x06, 0x48, 0x8d, 0x4c, 0x24, 0x20, 0xc5, 0xf8, 0x10, 0x00, 0xc5, 0xf8, 0x29, 0x01, 0xe8, 0xad, 0x56, 0x02, 0x00, 0x48, 0x8b, 0x46, 0x08, 0x48, 0x89, 0xf9, 0x48, 0xc7, 0x00, 0x00, 0x00, 0x00};
        static const uint8_t body[] = {0x56, 0x57, 0x48, 0x83, 0xec, 0x48, 0x48, 0x8b, 0x01, 0x48, 0x8b, 0x49, 0x08, 0x48, 0x89, 0x44, 0x24, 0x20, 0x48, 0x89, 0x4c, 0x24, 0x28, 0x48, 0x85, 0xc0, 0x0f, 0x84, 0x89, 0x00, 0x00, 0x00, 0x48, 0x8d, 0x4c, 0x24, 0x20, 0xe8, 0x96, 0x92, 0x28, 0xfc, 0x48, 0x85, 0xc0, 0x74, 0x7a, 0x8b, 0xb8, 0x9c, 0x00, 0x00, 0x00, 0x48, 0x89, 0xc6, 0x89, 0xf9, 0xe8, 0xe1, 0x28, 0x98, 0xfb, 0x84, 0xc0, 0x74, 0x2b, 0x89, 0xf9, 0xe8, 0x86, 0xaa, 0x5a, 0x00, 0x48, 0x8b, 0x48, 0x18, 0x48, 0x85, 0xc9, 0x74, 0x34, 0xc5, 0xfa, 0x10, 0x80, 0x8c, 0x00, 0x00, 0x00, 0xc5, 0xfa, 0x59, 0x81, 0x9c, 0x00, 0x00, 0x00, 0x48, 0x83, 0xc4, 0x48, 0x5f, 0x5e, 0xe9, 0xe2, 0x58, 0x8d, 0x00, 0x48, 0x8d};
        constexpr size_t kBody = 0x4AABD90 - 0x4A866B0;
        std::vector<uint8_t> code(kBody + sizeof(body));
        memcpy(code.data(), handler, sizeof(handler));
        memcpy(code.data() + kBody, body, sizeof(body));
        uint8_t* base = code.data() - 0x4A866B0;  // where the exe would be, for the expected addresses
        uint32_t objId = 0, data = 0;
        uint8_t *lookup = nullptr, *has = nullptr, *comp = nullptr;
        const char* why = "";
        const bool ok = handlingDecode(code.data(), &objId, &data, &lookup, &has, &comp, &why);
        expect(ok && objId == 0x9C && data == 0x18 && lookup == base + 0xD35050 && has == base + 0x42E6B0 && comp == base + 0x5056860,
               "W21: the vehicle handling code is read out of the max-speed native");
        code[kBody + 0x5E] ^= 0xFF;  // the multiply on the data's top speed gone: refused
        expect(!handlingDecode(code.data(), &objId, &data, &lookup, &has, &comp, &why), "W21: a changed handling layout is refused");
        expect(!handlingDecode(nullptr, &objId, &data, &lookup, &has, &comp, &why), "W21: no handler: refused");
    }
    {  // W21: a held mass is written again when the game puts back only half of it, and let go once the car is gone or its
       // handle leads elsewhere (a slot reused): nothing is written through a component that isn't the car's any more
        struct Fake {
            alignas(16) uint8_t obj[0x100] = {}, comp[0x100] = {}, a[0x80] = {}, phys[0x300] = {};
        };
        static Fake car;
        static bool alive;
        static const Vehicle v{0x1111, 0x2222};
        *reinterpret_cast<uint32_t*>(car.obj + 0x9C) = 7;
        *reinterpret_cast<uint8_t**>(car.comp + 0x8) = car.a;
        *reinterpret_cast<uint8_t**>(car.a + 0x38) = car.phys;
        float* m = reinterpret_cast<float*>(car.phys + 0x22C);
        auto stock = [&] { m[0] = 1565.f, m[4] = 1.f / 1565.f, m[6] = 150.f, m[7] = 6.28319f; };  // +0x22C, +0x23C, +0x244, +0x248
        stock();
        using LookupFn = uint8_t* (*)(const Entity*);
        using HasFn = bool (*)(uint32_t);
        using CompFn = uint8_t* (*)(uint32_t);
        LookupFn lookup = [](const Entity* e) -> uint8_t* { return alive && *e == v ? car.obj : nullptr; };
        HasFn hasFn = [](uint32_t id) { return id == 7; };
        CompFn compFn = [](uint32_t id) -> uint8_t* { return id == 7 ? car.comp : nullptr; };
        alive = true;
        handlingFakeForTest(reinterpret_cast<uint8_t*>(lookup), reinterpret_cast<uint8_t*>(hasFn), reinterpret_cast<uint8_t*>(compFn), 0x9C, 0x18,
                            [](uint64_t a, uint64_t b) { return alive && a == v.a && b == v.b; });
        OnScriptThread on;
        const BOOL set = vehicleHandlingSet(v, VH_HANDLING_MASS, 6260.f), capSet = vehicleHandlingSet(v, VH_HANDLING_TURN_CAP, 0.5f);
        const bool written = m[0] == 6260.f && fabsf(m[4] * 6260.f - 1.f) < 1e-4f && m[7] == 0.5f;
        m[0] = 1564.6f, m[7] = 6.28319f;  // the game puts back its mass (not the inverse) and its turn cap
        handlingTick();
        const bool heldAgain = m[0] == 6260.f && fabsf(m[4] * 6260.f - 1.f) < 1e-4f && m[7] == 0.5f;
        alive = false;  // the car deleted: DOES_ENTITY_EXIST false, its handle leads nowhere
        stock();
        handlingTick();
        handlingTick();
        const bool letGo = m[0] == 1565.f && m[7] == 6.28319f;
        alive = true;  // the slot in use again (the fake handle answers again): the hold is gone for good
        handlingTick();
        const bool staysGone = m[0] == 1565.f && m[7] == 6.28319f;
        expect(set && capSet && written && heldAgain && letGo && staysGone,
               "W21: a held mass and turn cap are written again when the game puts back its own (the mass without its "
               "inverse), and let go for good once the car is gone, so nothing is written through its old component");
        handlingFakeForTest(nullptr, nullptr, nullptr, 0, 0, nullptr);
    }
    {  // B21: ViceHook.log's writer thread: lines come out in order and soon, and handing one over doesn't wait for the disk
        const std::wstring path = scratch(L"logwriter.log");
        FILE* f = _wfsopen(path.c_str(), L"w", _SH_DENYNO);
        static LogWriter w;  // its thread outlives this block
        w.start(f);
        const ULONGLONG t0 = GetTickCount64();
        for (int i = 0; i < 20000; i++) w.add("line " + std::to_string(i));
        const ULONGLONG handed = GetTickCount64() - t0;
        std::string text;
        for (int k = 0; k < 100 && std::count(text.begin(), text.end(), '\n') < 20000; k++) {
            Sleep(20);
            text.clear();
            if (FILE* r = _wfsopen(path.c_str(), L"r", _SH_DENYNO)) {
                char b[4096];
                for (size_t n; (n = fread(b, 1, sizeof(b), r)) > 0;) text.append(b, n);
                fclose(r);
            }
        }
        const bool inOrder = text.rfind("line 0\nline 1\n", 0) == 0 && text.find("line 19999\n") != std::string::npos &&
                             text.find("line 9999\nline 10000\n") != std::string::npos;
        char d[160];
        snprintf(d, sizeof(d), "log writer: 20000 lines handed over in %llu ms, all in the file in order within 2 s", handed);
        expect(inOrder && w.waiting() == 0, d);
    }
    {
        // B25 with no game's natives bound (a stand-in): every field says unavailable with a reason, and get and set
        // fail cleanly; an unknown name is -1
        char why[160] = "";
        double v = 7;
        const int info = gameFieldInfo("vehicle.top_speed_modifier", why, sizeof(why));
        printf("  vehicle.top_speed_modifier with no game: %d, %s\n", info, why);
        expect(info == 0 && strstr(why, "unavailable: ") == why && strlen(why) > 13 &&
                   !gameFieldGet(Entity{1, 0}, "vehicle.top_speed_modifier", &v) && v == 7 &&
                   !gameFieldSet(Entity{1, 0}, "ped.knock_off_vehicle", 1) &&
                   gameFieldInfo("vehicle.nothing", why, sizeof(why)) == -1 && gameFieldInfo(nullptr, nullptr, 0) == -1,
               "game fields on a stand-in: unavailable with the reason, get and set FALSE, an unknown name -1");
    }
    {   // W28: paintNearest needs no game: the table is ViceHook's own
        uint32_t part = 0, colour = 0;
        float dist = -1.f;
        const bool exact = paintNearest(1, 0xB31B37, &part, &colour, &dist) && part == 0xC2526BAEu && colour == 0xB31B37u && dist < 0.01f;
        uint32_t gp = 0, gc = 0;
        float gd = -1.f;
        const bool green = paintNearest(1, 0x00FF00, &gp, &gc, &gd) && ((gc >> 8) & 255) > ((gc >> 16) & 255) + 40 && ((gc >> 8) & 255) > (gc & 255) + 40 && gd > 1.f;
        uint32_t keep = 77;
        float keepD = 5.f;
        const bool slots = !paintNearest(0, 0, &keep, nullptr, &keepD) && !paintNearest(6, 0, &keep, nullptr, &keepD) && keep == 77 && keepD == 5.f && paintNearest(5, 0x808080, nullptr, nullptr, nullptr);
        printf("  paintNearest: Pink in Paint 1 -> part %08X colour %06X distance %.3f; pure green -> %06X at %.1f\n", part, colour, dist, gc, gd);
        expect(exact && green && slots, "paintNearest with no game: Pink is found exactly, green gets a green one with a distance, slots 0 and 6 are refused");
    }
    if (argc >= 2) {
        // #87: under a layer the first scan can be of the layer's own exe, before the game is mapped. That scan maps
        // the exe's file; the game's scan must map the game's file, not read the game's offsets in the exe's
        g_base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
        const size_t own = scanNatives();
        printf("  #87: this exe first: %zu natives\n", own);
        g_natives.clear();
        g_base = reinterpret_cast<uint8_t*>(LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE)) - 2;
        if (reinterpret_cast<uintptr_t>(g_base) < 0x1000) { fprintf(stderr, "cannot map %ls\n", argv[1]); return 2; }
        g_imageFile = argv[1];  // the clean copy a patched handler is matched on (an image resource has no module name)
        size_t n = scanNatives();
        auto rva = [](uint64_t id) {
            auto it = g_natives.find(id);
            return it == g_natives.end() ? 0ull : static_cast<unsigned long long>(static_cast<uint8_t*>(it->second) - g_base);
        };
        printf("build %u, natives %zu, PLAYER_PED_ID +0x%llX, GET_FRAME_COUNT +0x%llX\n",
               ntOf(g_base)->FileHeader.TimeDateStamp, n, rva(kPlayerPedId), rva(kGetFrameCount));
        expect(n == 6820 && rva(kPlayerPedId) == 0x4504480 && rva(kGetFrameCount) == 0x3E85700 &&
                   rva(0xF9F5FD94F97BC258ull) == 0x3C13760,  // SET_ENTITY_COORDS
               "native scan");
        expect(namesGamePdb(g_base), "the game is known by its PDB name");
        {  // #75: another program writes a jump over a handler's first bytes; the scan still binds it there
            const uint64_t ids[4] = {kPlayerPedId, kGetFrameCount, kThisThread, 0x582C0998B0981713ull};  // and GET_GAME_TIMER
            uint8_t* at[4];
            uint8_t saved[4][16];
            DWORD old = 0;
            bool patched = true;
            for (int i = 0; i < 4; i++) {
                at[i] = static_cast<uint8_t*>(g_natives[ids[i]]);
                memcpy(saved[i], at[i], 16);
                patched = patched && VirtualProtect(at[i], 16, PAGE_WRITECOPY, &old);
                at[i][0] = 0xE9;  // jmp rel32, as a detour writes it, then filler over what the scan looks at
                memset(at[i] + 1, 0xCC, 15);
            }
            g_natives.clear();
            const size_t again = scanNatives();
            bool same = true;
            for (int i = 0; i < 4; i++) same = same && g_natives.count(ids[i]) && g_natives[ids[i]] == at[i];
            char d[160];
            snprintf(d, sizeof(d), "patched %d; natives %zu (was %zu), %zu through a patch", patched, again, n, g_nativesThroughDetour);
            expect(patched && again == n && same && g_nativesThroughDetour == 4,
                   "#75: four handlers with a jump over their first bytes still bind, at their own addresses");
            puts(d);
            for (int i = 0; i < 4; i++) memcpy(at[i], saved[i], 16);
            g_natives.clear();
            scanNatives();
        }
        {
            int n = -1, none = -1;
            uint8_t* at = static_cast<uint8_t*>(patternFind("80 3D ?? ?? ?? ?? 00 74 03 31 C0 C3 48 8B 0D ? ? ? ? B0 01 83 79 08 01 74 EE C3", &n));
            size_t size = 0;
            uint8_t* image = static_cast<uint8_t*>(getGameImage(&size));
            expect(n == 1 && at && image == g_base && at > image && at < image + size && !patternFind("C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3 C3", &none) && none == 0,
                   "patternFind: the autosave check once, inside getGameImage's range; a pattern that isn't there gives null and 0");
            expect(!patternFind("48 8B", nullptr) && !patternFind("ZZ 8B 05 00 00", nullptr) && !patternFind(nullptr, nullptr),
                   "patternFind: under 4 fixed bytes, a bad hex byte, null are refused");
        }
        expect(!namesGamePdb(reinterpret_cast<uint8_t*>(GetModuleHandleW(L"kernel32.dll"))),
               "another module is not taken for the game");
        // The natives "flow pass" calls by id (Discovery bit, stats bus pass and result), at their handlers in
        // natcalls.json of build 1.0.2.1.
        expect(rva(0xF7049FB4CE6EA969ull) == 0x3CD8A00 && rva(0xB3482A05B38622A2ull) == 0x44643D0 &&
                   rva(0xD247C0815238CA93ull) == 0x4464380,
               "flow pass natives F704 / B348 / D247 bound as in build 1.0.2.1");
        for (auto& fn : kFns)
            expect(g_base[fn.rva - 1] == 0xCC && memcmp(g_base + fn.rva, fn.head, 16) == 0, fn.what);
        // The engine patterns (patterns.cpp): each matches exactly once in this exe, at the address the code called
        // or read before they replaced it.
        ULONGLONG t0 = GetTickCount64();
        patternsResolve(g_base);
        printf("patterns searched in %llu ms\n", GetTickCount64() - t0);
        for (int i = 0; i < P_COUNT; i++) {
            const PatternResult& r = pattern(static_cast<EnginePattern>(i));
            unsigned long long at = r.at ? static_cast<unsigned long long>(r.at - g_base) : 0;
            char what[128];
            snprintf(what, sizeof(what), "pattern %s: %d match, game+0x%llX (1.0.2.1 address 0x%X)", r.name, r.matches, at,
                     kPatternWas[i]);
            expect(r.matches == 1 && at == kPatternWas[i], what);
            printf("  %s\n", what);
        }
        char pats[256];
        getPatterns(pats, sizeof(pats));
        expect(strcmp(pats, "50 of 50 engine patterns resolved") == 0 && patternNeed({P_PIN, P_UNPIN}).empty(), pats);
        expect(autosaveRunning() == 0, "autosaveRunning reads the job global: no job in the exe on disk, so 0");
        // Vehicle parts (src/vehparts.cpp): what the add-a-part native's code says, as read by hand from build 1.0.2.1.
        {
            VehPartsCode d{};
            const char* why = "";
            bool ok = vehPartsDecode(static_cast<uint8_t*>(nativeHandler(0xF8D9720AB9633C40ull)),
                                     static_cast<uint8_t*>(nativeHandler(0xBAF45734DD937C4Eull)), &d, &why);
            auto at = [](uint8_t* p) { return static_cast<unsigned long long>(p - g_base); };
            char what[256];
            snprintf(what, sizeof(what),
                     "vehicle parts decoded (%s): lock +0x%llX lookup +0x%llX id +0x%X comp +0x%llX catalogue +0x%llX "
                     "base +0x%llX apply +0x%llX list +0x%X/+0x%X waiting +0x%X/+0x%X",
                     why, at(d.lock), at(d.lookup), d.objId, at(d.comp), at(d.catalogue), at(d.recordBase), at(d.apply),
                     d.count, d.list, d.pendingAdd, d.pendingRemove);
            printf("  %s\n", what);
            expect(ok && at(d.lock) == 0xAAD44E0 && at(d.lockFn) == 0x4B40 && at(d.unlockFn) == 0x4D9DAB0 &&
                       at(d.lookup) == 0xD35050 && d.objId == 0x9C && at(d.comp) == 0x4E68150 &&
                       at(d.catalogue) == 0xAB83EB8 && at(d.apply) == 0x3D1E560 && d.count == 0x304 &&
                       d.list == 0x308 && d.pendingAdd == 0x288 && d.pendingRemove == 0x290 && at(d.remove) == 0x3D1E200,
                   what);
            const char* none = "";
            expect(!vehPartsDecode(static_cast<uint8_t*>(nativeHandler(0xF9F5FD94F97BC258ull)),
                                   static_cast<uint8_t*>(nativeHandler(0xBAF45734DD937C4Eull)), &d, &none) && *none,
                   "vehicle parts: another native's handler is refused, with the reason");
        }
        {
            // B25: each named field read out of its native's code, at the addresses seen in 1.0.2.1's disassembly
            struct { const char* name; uint32_t offset; unsigned long long getter, lookup; } want[] = {
                {"vehicle.top_speed_modifier", 0x460, 0x4DB7A10, 0xD35050},
                {"vehicle.siren.state", 0x60, 0x4E9DBE0, 0xD35050},
                {"ped.knock_off_vehicle", 0xB08, 0x1B61240, 0x526E340},
            };
            for (auto& w : want) {
                uint32_t off = 0;
                uint8_t *getter = nullptr, *lookup = nullptr;
                const char* why = "";
                const bool ok = gameFieldDecode(w.name, &off, &getter, &lookup, &why);
                char what[200];
                snprintf(what, sizeof(what), "game field %s decoded (%s): +0x%X of the component from +0x%llX, object from +0x%llX",
                         w.name, why, off, static_cast<unsigned long long>(getter - g_base), static_cast<unsigned long long>(lookup - g_base));
                expect(ok && off == w.offset && static_cast<unsigned long long>(getter - g_base) == w.getter &&
                           static_cast<unsigned long long>(lookup - g_base) == w.lookup, what);
            }
            uint32_t off = 0;
            uint8_t *getter = nullptr, *lookup = nullptr;
            const char* why = "";
            expect(!gameFieldDecode("vehicle.no_such_field", &off, &getter, &lookup, &why) && *why,
                   "game fields: a name that isn't one is refused, with the reason");
            expect(gameFn("uilog.objective.set") == pattern(P_OBJECTIVE_SET).at && gameFn("uilog.objective.set") &&
                       !gameFn("uilog.no_such_fn") && !gameFn(nullptr),
                   "game functions by name: uilog.objective.set is the objective pattern, an unknown name is null");
        }
        // flow jump's GC check (kTlsHeap, kHeapCollections): the allocator's mov rcx, [r14+0x1470] and the collection's
        // two inc qword [rsi+0x3978].
        expect(heapAsWas(), "VM heap at TLS +0x1470 and its collection count at +0x3978 as in build 1.0.2.1");
        {
            uint32_t owner = 0, count = 0;
            const bool read = nativeLockOffsets(g_base + 0x4B40, &owner, &count);
            char what[128];
            snprintf(what, sizeof(what), "the natives' lock function says: owner id at game block +0x%X, count at +0x%X", owner, count);
            expect(read && owner == 0x1454 && count == 0x10, what);
        }
    }
    importTests();
    twoCopiesTests();  // last: it leaves ViceHook copies loaded
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
