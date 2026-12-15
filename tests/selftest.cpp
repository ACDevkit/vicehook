// Offline checks, no game code runs:
//   selftest.exe                                   the console's argument parser and the name table
//   selftest.exe <path>\game_scarlett_master.exe   also the native scan against a game dump (maps
//                                                  the exe as an image, binds natives by id as in game)
#include "../src/core.cpp"

namespace {

int g_failed;

void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

uint64_t f32(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    return b;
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
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-tracetest";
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

// Issue #9: a native that faults 3 plugin calls in a row is not called again; the console's calls
// neither count nor are cut off.
void cutoffTests() {
    g_tickThread = GetCurrentThreadId();
    g_current = reinterpret_cast<Script*>(1);  // nativeCall only checks that a script is running
    g_natives[0x2222] = reinterpret_cast<void*>(&flakyNative);
    auto call = [](bool counted) {
        nativeInit(0x2222);
        return (counted ? nativeCall() : nativeCallUncounted())[0];
    };
    g_faultNow = true;
    call(true), call(true);
    expect(nativeLastFault() == static_cast<int>(EXCEPTION_ACCESS_VIOLATION), "a fault is caught and reported");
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
}

// ViceHook.ini as Kerosene's ViceHook build writes it ([keys] console_key and reload_key by key name, [debug] perf_log),
// read as start() reads it, from a folder of its own; then what setHookKey writes, read back.
void hookIniTests() {
    bool names = true;
    for (int vk = 1; vk < 255; vk++)
        if (keyFromText(keyIniText(vk)) != vk) names = false, printf("  vk 0x%02X -> %s\n", vk, keyIniText(vk).c_str());
    expect(names, "ViceHook.ini: every key, as setHookKey writes it, reads back as that key");
    expect(keyFromText(" insert\r") == VK_INSERT && keyFromText("PAGE DOWN") == VK_NEXT && keyFromText("num 5") == VK_NUMPAD5 &&
               keyFromText("0x2D") == VK_INSERT && keyFromText("0") == 0 && keyFromText("0x30") == '0' &&
               keyFromText("none") == 0 && keyFromText("Off") == 0 && keyFromText("") == 0 && keyFromText("banana") == -1 &&
               keyFromText("0x1FF") == -1,
           "ViceHook.ini: key names in any case, 0xNN, none, off or 0 (no key, as in Kerosene's build); anything else is "
           "not a key");
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-initest";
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
    g_build = 0;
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
    wchar_t exe[MAX_PATH], tmp[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring built = std::wstring(exe).substr(0, std::wstring(exe).rfind(L'\\')) + L"\\ViceHook.dll";
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"vh-twocopies";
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

int wmain(int argc, wchar_t** argv) {
    buildTests();
    hookIniTests();
    parserTests();
    tracerTests();
    saveHoldTests();
    inputTests();    cutoffTests();
    // Before any search (or after one that found nothing) every feature that needs an engine pattern is off, and says
    // which pattern.
    expect(patternNeed({P_PIN, P_UNPIN}) == "off: engine pattern pin, unpin not found in this game (see ViceHook.log)",
           "no patterns resolved: spawning and pin are off, with the reason");
    {
        char pats[256];
        getPatterns(pats, sizeof(pats));
        expect(std::string(pats).rfind("0 of 7 engine patterns resolved; not found: pin, unpin, script_call", 0) == 0, pats);
    }
    if (argc >= 2) {
        g_base = reinterpret_cast<uint8_t*>(LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE)) - 2;
        if (reinterpret_cast<uintptr_t>(g_base) < 0x1000) { fprintf(stderr, "cannot map %ls\n", argv[1]); return 2; }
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
        expect(!namesGamePdb(reinterpret_cast<uint8_t*>(GetModuleHandleW(L"kernel32.dll"))),
               "another module is not taken for the game");
        // The natives "flow pass" calls by id (Discovery bit, stats bus pass and result), at their handlers in
        // natcalls.json of build 1.0.2.1.
        expect(rva(0xF7049FB4CE6EA969ull) == 0x3CD8A00 && rva(0xB3482A05B38622A2ull) == 0x44643D0 &&
                   rva(0xD247C0815238CA93ull) == 0x4464380,
               "flow pass natives F704 / B348 / D247 bound as in build 1.0.2.1");
        // The exe functions flow.cpp calls directly (kScriptCall, kNewObj): int3 padding, then their first 16 bytes.
        struct { uint32_t rva; uint8_t head[16]; const char* what; } fns[] = {
            {0x3DE1F10, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B},
             "script_call 0x3DE1F10 starts as in build 1.0.2.1"},
            {0x7CD470, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8D, 0x5C, 0x24, 0x28, 0x48, 0x89, 0xCE, 0x48},
             "newobj helper 0x7CD470 starts as in build 1.0.2.1"},
        };
        for (auto& fn : fns)
            expect(g_base[fn.rva - 1] == 0xCC && memcmp(g_base + fn.rva, fn.head, 16) == 0, fn.what);
        // The engine patterns (patterns.cpp): each matches exactly once in this exe, at the address the code called
        // or read before they replaced it.
        ULONGLONG t0 = GetTickCount64();
        patternsResolve(g_base);
        printf("patterns searched in %llu ms\n", GetTickCount64() - t0);
        const uint32_t was[P_COUNT] = {0x381A110, 0x205D410, 0x3DE1F10, 0x7CD470, 0xABCE178, 0xABCE1E8, 0x78B2680};
        for (int i = 0; i < P_COUNT; i++) {
            const PatternResult& r = pattern(static_cast<EnginePattern>(i));
            unsigned long long at = r.at ? static_cast<unsigned long long>(r.at - g_base) : 0;
            char what[128];
            snprintf(what, sizeof(what), "pattern %s: %d match, game+0x%llX (1.0.2.1 address 0x%X)", r.name, r.matches, at,
                     was[i]);
            expect(r.matches == 1 && at == was[i], what);
            printf("  %s\n", what);
        }
        char pats[256];
        getPatterns(pats, sizeof(pats));
        expect(strcmp(pats, "7 of 7 engine patterns resolved") == 0 && patternNeed({P_PIN, P_UNPIN}).empty(), pats);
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
        // flow jump's GC check (kTlsHeap, kHeapCollections): the allocator's mov rcx, [r14+0x1470] and the collection's
        // two inc qword [rsi+0x3978].
        const uint8_t heap[] = {0x49, 0x8B, 0x8E, 0x70, 0x14, 0, 0}, count[] = {0x48, 0xFF, 0x86, 0x78, 0x39, 0, 0};
        expect(memcmp(g_base + 0x5369279, heap, 7) == 0 && memcmp(g_base + 0x3E1B20D, count, 7) == 0 &&
                   memcmp(g_base + 0x3E1B347, count, 7) == 0,
               "VM heap at TLS +0x1470 and its collection count at +0x3978 as in build 1.0.2.1");
    }
    importTests();
    twoCopiesTests();  // last: it leaves ViceHook copies loaded
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
