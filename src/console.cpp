// The in-game native console. ` (the key left of 1, or ViceHook.ini's console_key) opens it; type a native's
// name and its arguments and the result shows. Every line and result also goes
// to ViceConsole.log, so trying out unnamed natives leaves a record to name
// them from. Keys don't reach the game or plugins while it is open.
//
// It runs as a ViceHook-owned script, so its native calls go through the same
// path as a plugin's.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/nativecaller.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {

struct Line {
    std::string text;
    uint32_t rgba;
};
struct Result {
    std::string type;
    uint64_t cells[10];
};

constexpr uint32_t kText = 0xE8EAF2FF, kDim = 0x9AA0B4FF, kAccent = 0xFF3E9AFF, kOk = 0x2EE6D6FF, kErr = 0xFF6B6BFF;

bool g_open;
std::string g_input;
size_t g_cursor;
std::vector<Line> g_lines;
int g_scroll;  // lines scrolled up from the bottom
std::vector<std::string> g_history;
int g_histPos = -1;
std::vector<std::string> g_queue;  // entered lines, run by the console script
std::vector<Result> g_results;     // $1, $2, ...
uint64_t g_scratch[8][8];          // &0 .. &7
std::vector<const NativeInfo*> g_suggest;
int g_repeatVk;
ULONGLONG g_repeatAt;
FILE* g_log;

const char* typeName(char c) {
    switch (c) {
        case 'i': return "int";
        case 'h': return "hash";
        case 'f': return "float";
        case 'b': return "bool";
        case 'e': return "entity";
        case 'v': return "vector3";
        default: return "any";
    }
}

std::string signature(const NativeInfo* n) {
    std::string s = std::string(n->name) + "(";
    for (const char* p = n->params; *p; p++) s += std::string(p == n->params ? "" : ", ") + typeName(*p);
    s += ")";
    if (*n->ret) s += std::string(" -> ") + (*n->ret == 'c' ? std::string(n->ret + 1) + " cells" : typeName(*n->ret));
    return s + "  [" + n->confidence + "]";
}

void record(const std::string& s) {
    if (!g_log) g_log = _wfsopen((vhDir() + L"\\ViceConsole.log").c_str(), L"a", _SH_DENYNO);
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
            s.c_str());
    fflush(g_log);
}

std::vector<std::pair<std::string, bool>>* g_capture;  // consoleRunCaptured: each line printed, and whether an error
void print(const std::string& s, uint32_t rgba = kText) {
    if (g_capture) g_capture->push_back({s, rgba == kErr});
    record(s);  // the screen and ViceConsole.log say the same
    g_lines.push_back({s, rgba});
    if (g_lines.size() > 400) g_lines.erase(g_lines.begin(), g_lines.begin() + 100);
    g_scroll = 0;
}

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    return s;
}

uint32_t joaat(const std::string& s) {
    uint32_t h = 0;
    for (unsigned char c : s) {
        h += static_cast<uint8_t>(tolower(c));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

bool parseInt(const std::string& t, uint64_t& out) {
    if (t.empty()) return false;
    const char* s = t.c_str();
    bool neg = *s == '-';
    if (neg) s++;
    char* end = nullptr;
    errno = 0;
    uint64_t v = strtoull(s, &end, (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? 16 : 10);
    if (end == s || *end || errno) return false;
    out = neg ? static_cast<uint64_t>(-static_cast<int64_t>(v)) : v;
    return true;
}

bool parseFloat(const std::string& t, float& out) {
    if (t.empty()) return false;
    char* end = nullptr;
    out = strtof(t.c_str(), &end);
    if (end && (*end == 'f' || *end == 'F')) end++;
    return end != t.c_str() && !*end;
}

bool parseBool(const std::string& t, uint64_t& out) {
    std::string u = upper(t);
    if (u == "TRUE" || u == "ON" || u == "YES" || u == "1") return out = 1, true;
    if (u == "FALSE" || u == "OFF" || u == "NO" || u == "0") return out = 0, true;
    return false;
}

bool quoted(const std::string& t) { return t.size() >= 2 && t.front() == '"' && t.back() == '"'; }

uint64_t floatCell(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    return b;
}

// Committed, readable and not a guard page (touching another thread's stack guard would break it).
bool readable(uint64_t p) {
    if (p < 0x10000 || p > 0x7FFFFFFEFFFFull) return false;
    MEMORY_BASIC_INFORMATION mi;
    return VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi)) && mi.State == MEM_COMMIT &&
           !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) && (mi.Protect & 0xEE);  // any readable protection
}

bool readMem(uint64_t p, void* out, size_t n) {
    if (!n || !readable(p) || !readable(p + n - 1)) return false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// A readable, NUL-terminated ASCII string at p: what an `any` cell often points to.
bool probeString(uint64_t p, char* out, size_t max) {
    if (!readable(p)) return false;
    __try {
        auto s = reinterpret_cast<const char*>(p);
        size_t i = 0;
        for (; i + 1 < max; i++) {
            char c = s[i];
            if (!c) break;
            if (c < 0x20 || c > 0x7E) return false;
            out[i] = c;
        }
        out[i] = 0;
        return i >= 2 && s[i] == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::string anyCell(uint64_t v) {
    char b[160];
    if (v <= 0xFFFF) snprintf(b, sizeof(b), "%llu", static_cast<unsigned long long>(v));
    else snprintf(b, sizeof(b), "0x%llX", static_cast<unsigned long long>(v));
    std::string s = b;
    char str[96];
    if (probeString(v, str, sizeof(str))) {
        s += " \"" + std::string(str) + "\"";
    } else if (v > 0xFFFF && v <= 0xFFFFFFFF) {
        float f;
        auto lo = static_cast<uint32_t>(v);
        memcpy(&f, &lo, 4);
        if (std::isfinite(f) && std::fabs(f) > 1e-4f && std::fabs(f) < 1e7f) {
            snprintf(b, sizeof(b), " (%gf?)", f);
            s += b;
        }
    }
    return s;
}

void addResult(const char* type, const uint64_t* cells, int n) {
    Result r{type, {}};
    memcpy(r.cells, cells, std::min(n, 10) * sizeof(uint64_t));
    g_results.push_back(r);
}

void updateSuggestions() {
    g_suggest.clear();
    size_t sp = g_input.find(' ');
    std::string word = upper(g_input.substr(0, sp));
    if (sp != std::string::npos || word.size() < 2 || word[0] == '#') return;
    size_t count;
    const NativeInfo* t = nativeTable(&count);
    for (int pass = 0; pass < 2 && g_suggest.size() < 8; pass++)
        for (size_t i = 0; i < count && g_suggest.size() < 8; i++) {
            bool pre = strncmp(t[i].name, word.c_str(), word.size()) == 0;
            if (pass == 0 ? pre : (!pre && strstr(t[i].name, word.c_str()))) g_suggest.push_back(&t[i]);
        }
}

void setInput(const std::string& s) {
    g_input = s;
    g_cursor = s.size();
    updateSuggestions();
}

void paste() {
    if (!OpenClipboard(nullptr)) return;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto w = static_cast<const wchar_t*>(GlobalLock(h))) {
            char b[1024];
            int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, b, sizeof(b), nullptr, nullptr);
            GlobalUnlock(h);
            std::string s(b, n > 0 ? n - 1 : 0);
            std::replace_if(s.begin(), s.end(), [](char c) { return c == '\r' || c == '\n' || c == '\t'; }, ' ');
            g_input.insert(g_cursor, s);
            g_cursor += s.size();
            updateSuggestions();
        }
    }
    CloseClipboard();
}

}  // namespace

void copyUtf8(char* out, int cap, const char* s) {
    if (!out || cap <= 0) return;
    size_t n = strlen(s);
    if (n >= static_cast<size_t>(cap)) {
        n = static_cast<size_t>(cap) - 1;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;  // s[n] continues a cut character
    }
    memcpy(out, s, n);
    out[n] = 0;
}

VH_API int keyToText(DWORD vk, char* out, int cap) {
    if (out && cap > 0) *out = 0;
    if (vk > 255) return 0;  // not a virtual-key code
    BYTE state[256] = {};
    for (int k : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU})
        if (keyDownRaw(k)) state[k] = 0x80;
    wchar_t w[8];
    // Flag 4: leave the keyboard's dead-key state alone (Windows 10 1607+).
    int n = ToUnicode(vk, MapVirtualKeyW(vk, MAPVK_VK_TO_VSC), state, w, 8, 4);
    if (n <= 0) return 0;
    char b[32];
    int m = WideCharToMultiByte(CP_UTF8, 0, w, n, b, sizeof(b) - 1, nullptr, nullptr);
    if (m <= 0 || static_cast<unsigned char>(b[0]) < 0x20) return 0;
    b[m] = 0;
    copyUtf8(out, cap, b);
    return m;
}

namespace {

void edit(int vk) {
    bool ctrl = keyDownRaw(VK_CONTROL), alt = keyDownRaw(VK_MENU);
    switch (vk) {
        case VK_RETURN:
            if (!g_input.empty()) {
                if (g_history.empty() || g_history.back() != g_input) g_history.push_back(g_input);
                g_queue.push_back(g_input);
            }
            g_histPos = -1;
            setInput("");
            return;
        case VK_ESCAPE: g_open = false; return;
        case VK_BACK:
            if (g_cursor) g_input.erase(--g_cursor, 1);
            updateSuggestions();
            return;
        case VK_DELETE:
            if (g_cursor < g_input.size()) g_input.erase(g_cursor, 1);
            updateSuggestions();
            return;
        case VK_LEFT: if (g_cursor) g_cursor--; return;
        case VK_RIGHT: if (g_cursor < g_input.size()) g_cursor++; return;
        case VK_HOME: g_cursor = 0; return;
        case VK_END: g_cursor = g_input.size(); return;
        case VK_PRIOR: g_scroll = std::min<int>(g_scroll + 8, std::max<int>(0, static_cast<int>(g_lines.size()) - 1)); return;
        case VK_NEXT: g_scroll = std::max(0, g_scroll - 8); return;
        case VK_UP:
        case VK_DOWN: {
            if (g_history.empty()) return;
            int n = static_cast<int>(g_history.size());
            if (vk == VK_UP) g_histPos = g_histPos < 0 ? n - 1 : std::max(0, g_histPos - 1);
            else if (g_histPos >= 0) g_histPos = g_histPos + 1 >= n ? -1 : g_histPos + 1;
            setInput(g_histPos < 0 ? "" : g_history[g_histPos]);
            return;
        }
        case VK_TAB:
            if (!g_suggest.empty()) setInput(std::string(g_suggest[0]->name) + " ");
            return;
    }
    if (ctrl && !alt) {
        if (vk == 'V') paste();
        return;
    }
    char b[32];
    int m = keyToText(static_cast<DWORD>(vk), b, sizeof(b));
    if (m <= 0) return;
    g_input.insert(g_cursor, b, m);
    g_cursor += m;
    updateSuggestions();
}

// Held keys repeat: after 400 ms, every 35 ms.
void repeatKeys() {
    if (!g_repeatVk) return;
    if (!keyDownRaw(g_repeatVk)) { g_repeatVk = 0; return; }
    if (GetTickCount64() < g_repeatAt) return;
    g_repeatAt = GetTickCount64() + 35;
    edit(g_repeatVk);
}

// ---------------------------------------------------------------------------
// Running lines
// ---------------------------------------------------------------------------
constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull;

uint64_t idOf(const char* name) {
    const NativeInfo* n = nativeByName(name);
    return n ? n->id : 0;
}

bool lookup(const std::string& word, char type, uint64_t out[2]) {
    std::string u = upper(word);
    if (u.size() > 1 && u[0] == '$') {
        uint64_t i;
        if (!parseInt(u.substr(1), i) || i < 1 || i > g_results.size()) return false;
        memcpy(out, g_results[i - 1].cells, 16);
        return true;
    }
    if (u[0] == '&' && type == 'a') {
        uint64_t i = 0;
        if (u.size() > 1 && (!parseInt(u.substr(1), i) || i > 7)) return false;
        memset(g_scratch[i], 0, sizeof(g_scratch[i]));
        out[0] = reinterpret_cast<uint64_t>(g_scratch[i]);
        return true;
    }
    Entity me = vh::invoke<Entity>(kPlayerPedId);
    if ((u == "ME" || u == "PLAYER") && type == 'e') return memcpy(out, &me, 16), true;
    if ((u == "VEH" || u == "VEHICLE") && type == 'e') {
        Entity v = vh::invoke<Entity>(idOf("GET_VEHICLE_PED_IS_USING"), me, FALSE);
        return memcpy(out, &v, 16), true;
    }
    if ((u == "HERE" || u == "POS") && type == 'v') {
        Vector3 p = vh::invoke<Vector3>(idOf("GET_ENTITY_COORDS"), me, FALSE);
        return memcpy(out, &p, 16), true;
    }
    return false;
}

// pin / unpin: keep a task object a native returned alive through the engine's own strong-handle
// helpers (docs/SPAWNING.md §2). Not natives: found by pattern (patterns.cpp), off without them.
uint64_t g_pins[8][4];   // the 32-byte holders; the first dword is the handle id, 0 when free
uint64_t g_pinned[8];    // the object each holds

DWORD engineCall(EnginePattern p, void* a, void* b) {  // pin: (holder, object), unpin: (holder)
    __try {
        reinterpret_cast<void (*)(void*, void*)>(pattern(p).at)(a, b);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

void pin(const std::vector<std::string>& t) {
    if (std::string off = patternNeed({P_PIN, P_UNPIN}); !off.empty()) return print("pin is " + off, kErr);
    uint64_t obj = 0, two[2];
    if (t.size() < 2 || !(parseInt(t[1], obj) || (t[1][0] == '$' && lookup(t[1], 'a', two) && (obj = two[0], true))) ||
        !readable(obj))
        return print("pin 0x<object>|$n  (a task object a native returned)", kErr);
    int k = 0;
    while (k < 8 && static_cast<uint32_t>(g_pins[k][0])) k++;
    if (k == 8) return print("all 8 pins are in use: unpin one", kErr);
    memset(g_pins[k], 0, sizeof(g_pins[k]));
    char b[128];
    if (DWORD f = engineCall(P_PIN, g_pins[k], reinterpret_cast<void*>(obj))) {
        snprintf(b, sizeof(b), "pin faulted (0x%08X)", static_cast<unsigned>(f));
        return print(b, kErr);
    }
    g_pinned[k] = obj;
    snprintf(b, sizeof(b), "pin %d holds 0x%llX, handle 0x%08X", k, static_cast<unsigned long long>(obj),
             static_cast<uint32_t>(g_pins[k][0]));
    print(b, static_cast<uint32_t>(g_pins[k][0]) ? kOk : kErr);
}

// "money": the four balances on one line; checking says "not open" for a save whose account the game hasn't opened yet
// (its bucket has no cash stack, so $0 would be a guess) and "unreadable" when it can't be read
void money() {
    auto dollars = [](int64_t v) { return v < 0 ? std::string("unreadable") : "$" + std::to_string(v); };
    std::string checking = "unreadable";
    if (const int stacks = checkingStacks(); stacks == 0) checking = "not open";
    else if (stacks > 0) checking = dollars(moneyGet(VH_MONEY_CHECKING));
    print("wallet " + dollars(moneyGet(VH_MONEY_WALLET)) + ", stash " + dollars(moneyGet(VH_MONEY_STASH)) + ", checking " + checking +
          ", savings " + dollars(moneyGet(VH_MONEY_SAVINGS)), kOk);
}
void unpin(const std::vector<std::string>& t) {
    uint64_t k = 0;
    if (t.size() < 2) {  // list them
        int n = 0;
        for (int i = 0; i < 8; i++)
            if (static_cast<uint32_t>(g_pins[i][0])) {
                char b[96];
                snprintf(b, sizeof(b), "pin %d: 0x%llX, handle 0x%08X", i, static_cast<unsigned long long>(g_pinned[i]),
                         static_cast<uint32_t>(g_pins[i][0]));
                print(b), n++;
            }
        return print(n ? "unpin N releases one" : "nothing pinned", kDim);
    }
    if (!parseInt(t[1], k) || k > 7 || !static_cast<uint32_t>(g_pins[k][0])) return print("no pin " + t[1], kErr);
    if (DWORD f = engineCall(P_UNPIN, g_pins[k], nullptr)) {
        char b[64];
        snprintf(b, sizeof(b), "unpin faulted (0x%08X)", static_cast<unsigned>(f));
        return print(b, kErr);
    }
    g_pins[k][0] = 0;
    print("released pin " + std::to_string(k), kOk);
}

// The calling script program, as the task builder (0x192D3C0) finds it: [block + 0x1478]->vtbl[4](), through
// the game's TLS slot (spawn.cpp finds it: it differs between layers and runs).
uint64_t currentProgram() { return vhScriptProgram(); }

// tasktypes [token]: the program's type ranges (24-byte entries: +0x00 module, +0x10 first token, +0x14 end),
// or the 136-byte type record a token selects. Read-only.
void taskTypes(const std::vector<std::string>& t) {
    if (!storyLayoutKnown()) return print("tasktypes does not know this game build's programs", kErr);
    uint64_t prog = currentProgram();
    uint64_t tab = 0;
    uint32_t count = 0;
    char b[200];
    if (!prog || !readMem(prog + 0x148, &tab, 8) || !readMem(prog + 0x144, &count, 4))
        return print("no script program on this thread", kErr);
    snprintf(b, sizeof(b), "program 0x%llX: %u type ranges at 0x%llX", static_cast<unsigned long long>(prog), count,
             static_cast<unsigned long long>(tab));
    print(b, kOk);
    uint64_t want = 0;
    bool one = t.size() > 1 && parseInt(t[1], want);
    for (uint32_t i = 0; i < count && i < 4096; i++) {
        struct { uint64_t mod, x; uint32_t base, end; } e;
        if (!readMem(tab + i * 24ull, &e, 24)) return print("table not readable", kErr);
        if (one && !(want >= e.base && want < e.end)) continue;
        uint64_t recs = 0;
        readMem(e.mod + 0x30, &recs, 8);
        char name[64] = "";
        uint64_t np = 0;  // a name pointer, if the module has one near its start
        for (int o = 0; o < 0x30 && !name[0]; o += 8)
            if (readMem(e.mod + o, &np, 8)) probeString(np, name, sizeof(name));
        snprintf(b, sizeof(b), "[%u] tokens %u..%u  module 0x%llX  records 0x%llX  %s", i, e.base, e.end - 1,
                 static_cast<unsigned long long>(e.mod), static_cast<unsigned long long>(recs), name);
        print(b);
        if (!one) continue;
        uint64_t rec = recs + (want - e.base) * 136;
        uint64_t q[17];
        if (!readMem(rec, q, 136)) return print("record not readable", kErr);
        int32_t six = static_cast<int32_t>(q[13] >> 32);  // dword +0x6C: negative = refused
        snprintf(b, sizeof(b), "token %llu record 0x%llX: +0x6C = %d (%s), +0x70 = 0x%08X, +0x72 = %u",
                 static_cast<unsigned long long>(want), static_cast<unsigned long long>(rec), six,
                 six < 0 ? "refused" : "accepted", static_cast<uint32_t>(q[14]), static_cast<unsigned>((q[14] >> 16) & 0xFF));
        print(b, six < 0 ? kErr : kOk);
        for (int o = 0; o < 17; o += 2) {
            char s[64] = "";
            for (int k = o; k < o + 2 && k < 17 && !s[0]; k++) probeString(q[k], s, sizeof(s));
            snprintf(b, sizeof(b), "+%03X  %016llX %016llX  %s", o * 8, static_cast<unsigned long long>(q[o]),
                     static_cast<unsigned long long>(o + 1 < 17 ? q[o + 1] : 0), s);
            print(b);
        }
        return;
    }
    if (one) print("no range holds token " + t[1] + " in this program: the builder would take its error path", kErr);
}

// spawn object|vehicle|ped KEY|$n: 3 m from you (vehicles and peds face your way). The result goes in $n like a native's.
void spawn(const std::vector<std::string>& t) {
    uint64_t key = 0, two[2];
    std::string kind = t.size() > 1 ? upper(t[1]) : "";
    if (t.size() < 3 || !(kind == "VEHICLE" || kind == "PED" || kind == "OBJECT") ||
        !(parseInt(t[2], key) || (t[2][0] == '$' && lookup(t[2], 'a', two) && (key = two[0], true))))
        return print("spawn object|vehicle|ped 0x<model key>|$n [plate TEXT]   (GET_ENTITY_MODEL veh gives a key)", kErr);
    uint64_t me[2];
    if (!lookup("me", 'e', me)) return print("no player", kErr);
    Entity ped{me[0], me[1]};
    Vector3 p = vh::invoke<Vector3>(idOf("GET_ENTITY_COORDS"), ped, FALSE);
    float h = vh::invoke<float>(idOf("GET_ENTITY_HEADING"), ped) * 3.14159265f / 180.0f;
    p.x -= 3.0f * sinf(h), p.y += 3.0f * cosf(h);  // GTA headings: 0 faces +y, counter-clockwise
    Entity e;
    float deg = h * 180.0f / 3.14159265f;
    BOOL ok = kind == "VEHICLE" ? spawnVehicle(key, p, deg, &e) : kind == "PED" ? spawnPed(key, p, deg, &e) : spawnObject(key, p, &e);
    if (!ok) return print("the game refused it (ViceHook.log says why)", kErr);
    uint64_t cells[2] = {e.a, e.b};
    addResult("e", cells, 2);
    print("$" + std::to_string(g_results.size()) + " = " + formatCells("e", cells, 2), kOk);
    if (kind == "VEHICLE" && t.size() > 4 && upper(t[3]) == "PLATE") {  // spawn vehicle KEY plate TEXT (_ for a space)
        std::string text = t[4];
        for (char& c : text) if (c == '_') c = ' ';
        print(vehiclePlateSet(e, text.c_str()) ? "plate text set" : "plate text not set (1 to 8 of A-Z 0-9)", kOk);
    }
}

// rpfmod info | list | install PATH | uninstall NAME | job N: the vicerpf mod exports (src/rpfmods.cpp).
void printLines(const std::string& s, uint32_t rgba, size_t last) {
    std::vector<std::string> lines;
    for (size_t a = 0, b; a < s.size(); a = b + 1) {
        b = s.find('\n', a);
        if (b == std::string::npos) b = s.size();
        if (b > a) lines.push_back(s.substr(a, b - a));
    }
    for (size_t i = lines.size() > last ? lines.size() - last : 0; i < lines.size(); ++i) print(lines[i], rgba);
}

void rpfmodCommand(const std::vector<std::string>& t) {
    const std::string sub = t.size() > 1 ? upper(t[1]) : "INFO";
    auto started = [](int job) {
        print("vicerpf job " + std::to_string(job) + " started: rpfmod job " + std::to_string(job) + " shows how it goes", kOk);
    };
    if (sub == "INFO") {
        char buf[4096];
        rpfModInfo(buf, sizeof(buf));
        return printLines(buf, kOk, 10);
    }
    if (sub == "LIST") return started(rpfModList());
    if (sub == "INSTALL" || sub == "UNINSTALL") {
        if (t.size() < 3) return print(sub == "INSTALL" ? "install what? (a mod folder or zip)" : "uninstall which mod? (its name)", kErr);
        std::string arg = t[2];
        for (size_t i = 3; i < t.size(); ++i) arg += " " + t[i];  // a path with spaces, unquoted
        return started(sub == "INSTALL" ? rpfModInstall(arg.c_str()) : rpfModUninstall(arg.c_str()));
    }
    if (sub == "JOB" && t.size() > 2) {
        const int job = atoi(t[2].c_str());
        const int state = rpfModJobState(job);
        const char* names[] = {"unknown", "failed", "queued", "running", "done: the game uses it from the next start"};
        if (state < VH_RPFMOD_UNKNOWN || state > VH_RPFMOD_DONE) return print("job " + t[2] + ": state " + std::to_string(state), kErr);
        print("job " + t[2] + ": " + names[state + 2], state == VH_RPFMOD_FAILED || state == VH_RPFMOD_UNKNOWN ? kErr : kOk);
        const int n = rpfModJobOutput(job, nullptr, 0);
        if (n <= 0) return;
        std::string out(static_cast<size_t>(n) + 1, '\0');
        rpfModJobOutput(job, out.data(), n + 1);
        out.resize(strlen(out.c_str()));
        return printLines(out, kText, 20);
    }
    print("rpfmod info | list | install PATH | uninstall NAME | job N", kErr);
}

void help() {
    const std::string reload = "reload                reload the plugins (reload key: " + hookKeyText(VH_KEY_RELOAD) + ")";
    for (const char* s : {
             "NAME args...      call a native, e.g. SET_CLOCK_TIME 12 0 0  or  GET_ENTITY_COORDS me false",
             "   args: numbers, true/false, \"text\" (its hash), me, veh, here (your position), x y z for a",
             "   vector, $1 $2 ... (earlier results), &0 .. &7 (a zeroed buffer for natives that write through",
             "   a pointer; shown after the call)",
             "call 0xID cells...    any native id with raw cells (ints, 1.5f floats, \"text\", &0)",
             "peek ADDR|$n|&n [bytes]   memory as 64-bit words (a task object a native returned, a buffer)",
             "pin ADDR|$n           hold a task object strongly so it isn't reclaimed; unpin [N] lists/releases",
             "bundle                zip the logs, crash report, settings, plugin list and versions for a bug report (nothing is sent)",
             "money                 wallet, stash, checking and savings; checking says not open before the save has the account",
             "plate get|set $n [TEXT]  a vehicle's plate text; set takes until the plate is drawn (_ stands for a space)",
             "updates [yes|no|check]  the update check: its answer, and what it found (yes or no answers it; check starts a pass)",
             "part list|fits|add|remove $n [HEXID]  a vehicle's parts (part value HEXID FIELDHEX: a wheel step's number)",
             "tasktypes [token]     this script program's task type ranges, or the record a token selects",
             "spawn object|vehicle|ped KEY [plate TEXT]  create one 3 m in front of you (KEY: a 64-bit model key or $n; a vehicle can take a plate text, _ for a space)",
             "find TEXT             natives whose name contains TEXT",
             "rpfmod info | list | install PATH | uninstall NAME | job N   vicerpf mods: each starts a job (job N:",
             "   its state and vicerpf's last lines); what a job builds is used from the next start",
             "perf                  each plugin's time per frame (one over 5 ms is named in ViceHook.log)",
             "pools                 how full the ped, vehicle and object pools are (in use / room)",
             "info NAME             a native's parameters, id, address and confidence",
             "trace NAME|PREFIX*|0xID   log the game's own calls to it into ViceTrace.log",
             "flow [active [N] | finished [N] | node NODE | guid NODE | post NODE PORT [KIND]]   story flow runner:",
             "   status, node ids, an active node's entry or content GUID, complete a node",
             "flow pass NODE [CODE]  give an active content node the result CODE (default 0) as a mission end does",
             "   (only while that mission has not been started; refused while a mission holds the runner)",
             "flow arm NODE... [code=N] | flow arm [clear]   pass each node on the first frame it can be passed",
             "cash              run the story cheat playercash (+$250,000, as far as the carried cash has room)",
             "flow ctl | stop | start | jump NODE... [flags=30] [restart=1] [timeout=18000]   flow controller:",
             "   status, StopFlow / StartFlow, the game's flow jump (triggers real autosaves: back up saves first;",
             "   jump from free roam, not mid-mission; its outcome shows when it ends, frames later)",
             "trace count [seconds] count calls to every native (default 10 s); trace: status; untrace: stop",
             "trace find V1 V2 ...  log every game call that passes or gets back one of these u32 values",
             reload.c_str(),
             "overlayshot           save the overlay's next frame (menus, notifications) as ViceOverlay.png",
             "frameshot             save the next frame the game presents (the overlay in it with in_frame) as ViceFrame.png",
             "pad BUTTON... [ms]    press pad buttons for ms (150) on pad slot 0, for test scripts (A B X Y START BACK",
             "   LB RB LT RT UP DOWN LEFT RIGHT): the game and plugins see them, a pad plugged in or not; after the first, or",
             "   pad CONNECT, slot 0 stays a connected pad, so the layer keeps polling it",
             "   sticks too: LX= LY= RX= RY= from -1 to 1, up and right positive (pad LX=-1 RT 3000: steer left, throttle)",
             "key NAME... [ms]      press keys for ms (150) as plugins get them, focus or not, for test scripts (F1-F24",
             "   ENTER ESC BACK UP DOWN LEFT RIGHT TAB SPACE DELETE, a letter or digit); the game doesn't get them",
             "view                  whether pads reach the game now: in front, in plain view, or held (and by what)",
             "where                 the mods folder and ViceHook.log's path",
             "log [N] [TEXT]        the last N (20) lines of ViceHook.log, only those with TEXT when given",
             "lua [@MOD] CODE       run CODE in the Lua host (ViceLua.asi, or ViceMenu with Lua mods), in a fresh",
             "   sandbox or in loaded mod MOD's environment: what it prints and returns comes back, within 5 s",
             "   (lua [@MOD] b64:BASE64 for code of several lines)",
             "menu                  the plugin menu pages as JSON, a page a line, then ViceMenu's own tree if it answers",
             "# text                a note in ViceConsole.log      clear: empty this screen",
         })
        print(s, kDim);
}

void callNative(uint64_t id, const char* name, const char* params, const char* ret,
                const std::vector<std::string>& toks, size_t first) {
    if (!nativeExists(id)) return print(std::string(name) + " is not in this game build", kErr);
    std::vector<uint64_t> cells;
    std::string err;
    if (!consoleArgs(params, toks, first, lookup, cells, err)) return print(err, kErr);
    nativeInit(id);
    for (uint64_t c : cells) nativePush64(c);
    uint64_t r[16];
    memcpy(r, nativeCallUncounted(), sizeof(r));
    if (int fault = nativeLastFault()) {
        char b[96];
        snprintf(b, sizeof(b), "%s faulted (0x%08X): wrong arguments?", name, static_cast<unsigned>(fault));
        return print(b, kErr);
    }
    std::string out;
    if (*ret) {
        int n = cellsOf(ret);
        addResult(ret, r, n);
        out = "$" + std::to_string(g_results.size()) + " = " + formatCells(ret, r, n);
    } else {
        out = "done";
    }
    print(out, kOk);
    for (size_t i = first; i < toks.size(); i++) {
        if (toks[i][0] != '&') continue;
        uint64_t k = 0;
        if (toks[i].size() > 1) parseInt(toks[i].substr(1), k);
        if (k > 7) continue;
        std::string s = toks[i] + " = " + formatCells("aaaa", g_scratch[k], 4);
        print(s, kOk);
    }
}

// pad and key: input state only, so the pipe runs them on its own thread too (they answer while the game holds its
// scripts, as under the pause menu). T: the line's words; *OK false for an error. The answer is one line.
std::string pressCommand(const std::vector<std::string>& t, bool* ok) {
    *ok = false;
    uint64_t ms = 150;
    if (upper(t[0]) == "PAD") {  // a pad button pressed where no keys file reaches (larp)
        static const struct { const char* name; WORD bit; } kButtons[] = {
            {"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B}, {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
            {"START", XINPUT_GAMEPAD_START}, {"BACK", XINPUT_GAMEPAD_BACK}, {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER},
            {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER}, {"UP", XINPUT_GAMEPAD_DPAD_UP}, {"DOWN", XINPUT_GAMEPAD_DPAD_DOWN},
            {"LEFT", XINPUT_GAMEPAD_DPAD_LEFT}, {"RIGHT", XINPUT_GAMEPAD_DPAD_RIGHT}, {"LT", kPadLT}, {"RT", kPadRT}};
        WORD bits = 0;
        int16_t axes[4] = {};
        bool anyAxis = false;
        static const char* const kAxes[] = {"LX=", "LY=", "RX=", "RY="};  // sticks, -1 to 1, up and right positive
        if (t.size() == 2 && upper(t[1]) == "CONNECT") {  // a pad present before the first press: the layer polls it
            padConnect();
            *ok = true;
            return "pad: slot 0 reads as a connected pad from now on";
        }
        for (size_t i = 1; i < t.size(); i++) {
            const std::string w = upper(t[i]);
            bool known = false;
            for (const auto& b : kButtons)
                if (w == b.name) bits |= b.bit, known = true;
            for (int a = 0; a < 4 && !known; a++) {
                if (w.rfind(kAxes[a], 0) != 0) continue;
                char* end = nullptr;
                const double v = strtod(w.c_str() + 3, &end);
                if (w.size() <= 3 || *end || !(v >= -1.0 && v <= 1.0)) return "pad: " + t[i] + " wants a value from -1 to 1";
                axes[a] = static_cast<int16_t>(v < 0 ? v * 32768.0 : v * 32767.0), anyAxis = known = true;
            }
            if (!known && !(parseInt(t[i], ms) && ms > 0 && ms <= 5000))
                return "pad A|B|X|Y|START|BACK|LB|RB|LT|RT|UP|DOWN|LEFT|RIGHT|LX=|LY=|RX=|RY= ... [ms, 1 to 5000]: what is " + t[i] + "?";
        }
        if (!bits && !anyAxis) return "pad: which button or stick? (A, B, X, Y, START, BACK, LB, RB, LT, RT, UP, DOWN, LEFT, RIGHT, LX=, LY=, RX=, RY=)";
        padPress(bits, static_cast<DWORD>(ms), anyAxis ? axes : nullptr);
        *ok = true;
        return "pad: pressed for " + std::to_string(ms) + " ms";
    }
    // key: keys as plugins get them, focus or not (the game doesn't)
    static const struct { const char* name; int vk; } kKeys[] = {
        {"ENTER", VK_RETURN}, {"ESC", VK_ESCAPE}, {"BACK", VK_BACK}, {"UP", VK_UP}, {"DOWN", VK_DOWN},
        {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}, {"TAB", VK_TAB}, {"SPACE", VK_SPACE}, {"DELETE", VK_DELETE}};
    std::vector<int> vks;
    for (size_t i = 1; i < t.size(); i++) {
        const std::string w = upper(t[i]);
        int vk = 0;
        for (const auto& k : kKeys)
            if (w == k.name) vk = k.vk;
        if (!vk && w.size() >= 2 && w[0] == 'F' && w.find_first_not_of("0123456789", 1) == std::string::npos) {
            const int n = atoi(w.c_str() + 1);
            if (n >= 1 && n <= 24) vk = VK_F1 + n - 1;
        }
        if (!vk && w.size() == 1 && isalnum(static_cast<unsigned char>(w[0]))) vk = w[0];
        if (vk) vks.push_back(vk);
        else if (!(parseInt(t[i], ms) && ms > 0 && ms <= 5000))
            return "key NAME... [ms, 1 to 5000]: F1-F24, ENTER, ESC, BACK, UP, DOWN, LEFT, RIGHT, TAB, SPACE, DELETE, a "
                   "letter or digit. What is " + t[i] + "?";
    }
    if (vks.empty()) return "key: which key?";
    for (int vk : vks) keyPress(vk, static_cast<DWORD>(ms));
    *ok = true;
    return "key: pressed for " + std::to_string(ms) + " ms";
}

// ---- where, log, lua: for programs on the control pipe (tools/mcp.py), and handy typed too
std::string utf8(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// The last N lines of ViceHook.log, only those holding TEXT when it is given: read from the end, at most 4 MiB back.
void logTail(const std::vector<std::string>& t, const std::string& line) {
    uint64_t n = 20;
    size_t textAt = 1;
    if (t.size() > 1 && parseInt(t[1], n)) textAt = 2;
    if (n < 1 || n > 500) return print("log [N, 1 to 500] [TEXT]: the last N lines of ViceHook.log, with TEXT in them", kErr);
    std::string text;
    if (t.size() > textAt) {  // the rest of the line as typed, spaces and all
        size_t at = 0;
        for (size_t i = 0; i < textAt; i++) at = line.find(t[i], at) + t[i].size();
        text = line.substr(line.find_first_not_of(' ', at));
    }
    std::string data;
    if (FILE* f = _wfopen((vhDir() + L"\\ViceHook.log").c_str(), L"rb")) {
        _fseeki64(f, 0, SEEK_END);
        const long long size = _ftelli64(f), from = size > (4ll << 20) ? size - (4ll << 20) : 0;
        _fseeki64(f, from, SEEK_SET);
        data.resize(static_cast<size_t>(size - from));
        data.resize(fread(data.data(), 1, data.size(), f));
        fclose(f);
    }
    std::vector<std::string> picked;
    for (size_t end = data.size(); end > 0 && picked.size() < n;) {
        size_t start = data.rfind('\n', end - 1);
        start = start == std::string::npos ? 0 : start + 1;
        std::string l = data.substr(start, end - start);
        while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
        if (!l.empty() && l.rfind("> log", 0) != 0 && (text.empty() || l.find(text) != std::string::npos)) picked.push_back(l);
        end = start > 0 ? start - 1 : 0;
    }
    if (picked.empty()) return print(text.empty() ? "ViceHook.log is empty" : "no line has " + text, kDim);
    for (auto i = picked.rbegin(); i != picked.rend(); ++i) print(*i, kText);
}

// lua [@MOD] CODE: the code goes out on the event bus as "vicehook.lua.run" {"id","code"} (with "mod" for @MOD); the
// Lua host (ViceLua.asi, or ViceMenu with its Lua mods) runs it as a chunk in a fresh sandbox, or in the loaded mod
// MOD's environment, and answers "vicehook.lua.result" {"id","ok","out"} (with "mod" when it ran in one). This waits
// up to 5 s for that answer, in the console's script, and prints its lines.
struct LuaAnswer {
    int id = 0;
    bool got = false, ok = false, inMod = false;
    std::vector<std::string> out;
};
LuaAnswer g_lua;
int g_luaNext = 1, g_luaSub = 0;

std::string jsonText(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else o += static_cast<char>(c);
    }
    return o + "\"";
}

// A JSON string starting at s[i] (the opening quote): its text, and i past the closing quote. \uXXXX below 0x80 only;
// others become '?'. Enough for the Lua host's answer, which this side asked for.
std::string jsonString(const std::string& s, size_t& i) {
    std::string o;
    for (i++; i < s.size() && s[i] != '"'; i++) {
        if (s[i] != '\\' || i + 1 >= s.size()) { o += s[i]; continue; }
        const char e = s[++i];
        if (e == 'n') o += '\n';
        else if (e == 't') o += '\t';
        else if (e == 'r') o += '\r';
        else if (e == 'u' && i + 4 < s.size()) {
            const int c = static_cast<int>(strtol(s.substr(i + 1, 4).c_str(), nullptr, 16));
            o += c > 0 && c < 0x80 ? static_cast<char>(c) : '?';
            i += 4;
        } else o += e;
    }
    i++;
    return o;
}

void luaResult(const char*, const char* json, void*) {
    const std::string j = json ? json : "";
    const size_t idAt = j.find("\"id\"");
    if (idAt == std::string::npos || atoi(j.c_str() + j.find(':', idAt) + 1) != g_lua.id) return;  // another caller's
    g_lua.ok = j.find("\"ok\":true") != std::string::npos || j.find("\"ok\": true") != std::string::npos;
    g_lua.inMod = j.find("\"mod\"") != std::string::npos;
    g_lua.out.clear();
    const size_t outAt = j.find("\"out\"");
    if (outAt != std::string::npos) {
        size_t i = j.find('[', outAt);
        while (i != std::string::npos && i < j.size()) {
            i = j.find_first_of("\"]", i + 1);
            if (i == std::string::npos || j[i] == ']') break;
            g_lua.out.push_back(jsonString(j, i));
            i--;  // find_first_of starts after it
        }
    }
    g_lua.got = true;
}

}  // namespace

// The payload of a lua line ("lua [@MOD] CODE", CODE as text or b64:BASE64) for request ID, or "" and why in *ERR.
// MOD is a loaded mod's folder name: letters, digits, '_', '-' and '.', 1 to 64 of them.
std::string consoleLuaPayload(const std::string& line, int id, std::string* mod, std::string* err) {
    mod->clear();
    size_t at = line.find_first_not_of(" \t", line.find_first_of(" \t") == std::string::npos ? line.size() : line.find_first_of(" \t"));
    if (at != std::string::npos && line[at] == '@') {
        const size_t end = line.find_first_of(" \t", at);
        *mod = line.substr(at + 1, end == std::string::npos ? std::string::npos : end - at - 1);
        const bool named = !mod->empty() && mod->size() <= 64 &&
                           mod->find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.") == std::string::npos;
        if (!named) return *err = "lua @MOD CODE: MOD is a mod's folder name (letters, digits, _ - and ., up to 64)", "";
        at = end == std::string::npos ? end : line.find_first_not_of(" \t", end);
    }
    if (at == std::string::npos)
        return *err = "lua [@MOD] CODE: runs CODE in the game's Lua host (in mod MOD's environment) and prints what it printed and returned", "";
    std::string code = line.substr(at);
    if (code.rfind("b64:", 0) == 0) {  // code of several lines, from a program: base64, as a pipe line is one line
        std::string raw;
        int bits = 0, acc = 0;
        for (size_t i = 4; i < code.size(); i++) {
            const char c = code[i];
            const char* tab = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            const char* p = c ? strchr(tab, c) : nullptr;
            if (c == '=') break;
            if (!p) return *err = "lua b64:...: that isn't base64", "";
            acc = (acc << 6) | static_cast<int>(p - tab), bits += 6;
            if (bits >= 8) bits -= 8, raw += static_cast<char>((acc >> bits) & 0xFF);
        }
        code = raw;
    }
    std::string json = "{\"id\":" + std::to_string(id) + ",\"code\":" + jsonText(code);
    if (!mod->empty()) json += ",\"mod\":" + jsonText(*mod);
    json += "}";
    if (json.size() > 32 * 1024) return *err = "lua: the code is too long (the event bus takes 32 KiB)", "";
    return json;
}

// The plugin menu registry (menuPageAdd's pages) as one JSON object a page: {"page","title","items":[{"label",
// "kind","value"[, "options"][, "min","max","step"][, "link"]}]}, for the menu console line and the MCP server.
std::vector<std::string> consoleMenuLines() {
    static const char* kKinds[] = {"action", "toggle", "choice", "slider", "link", "info"};
    std::vector<std::string> out;
    int ids[256];
    const int n = (std::min)(menuPageList(ids, 256), 256);
    for (int i = 0; i < n; i++) {
        char title[256] = {};
        const int count = menuPageInfo(ids[i], title, sizeof(title));
        std::string j = "{\"page\":" + std::to_string(ids[i]) + ",\"title\":" + jsonText(title) + ",\"items\":[";
        for (int k = 0; k < count; k++) {
            VhMenuItem it{};
            it.size = sizeof(it);
            char label[256] = {}, options[2048] = {};
            if (menuItemInfo(ids[i], k, &it, label, sizeof(label), options, sizeof(options)) < 0) continue;
            if (j.back() != '[') j += ",";
            j += "{\"label\":" + jsonText(label) + ",\"kind\":\"" + (it.kind >= 0 && it.kind <= 5 ? kKinds[it.kind] : "?") +
                 "\",\"value\":" + std::to_string(it.value);
            if (it.kind == VH_ITEM_CHOICE) j += ",\"options\":" + jsonText(options);
            if (it.kind == VH_ITEM_SLIDER) j += ",\"min\":" + std::to_string(it.min) + ",\"max\":" + std::to_string(it.max) + ",\"step\":" + std::to_string(it.step);
            if (it.kind == VH_ITEM_LINK) j += ",\"link\":" + std::to_string(it.link);
            j += "}";
        }
        out.push_back(j + "]}");
    }
    return out;
}

namespace {

// menu: the registry's pages, then ViceMenu's own tree when it answers "vicehook.menu.tree" {"id"} with
// "vicehook.menu.tree.result" {"id",...} within 1 s (its JSON printed as it came).
std::string g_menuAnswer;
int g_menuId = 0, g_menuSub = 0;
void menuResult(const char*, const char* json, void*) {
    const std::string j = json ? json : "";
    const size_t idAt = j.find("\"id\"");
    if (idAt != std::string::npos && atoi(j.c_str() + j.find(':', idAt) + 1) == g_menuId) g_menuAnswer = j;
}
void menuRun() {
    const std::vector<std::string> pages = consoleMenuLines();
    if (pages.empty()) print("no plugin menu pages", kDim);
    for (const std::string& p : pages) print(p, kOk);
    g_menuAnswer.clear();
    g_menuId = g_luaNext++;
    if (!g_menuSub) g_menuSub = eventSubscribe(reinterpret_cast<HMODULE>(&__ImageBase), "vicehook.menu.tree.result", menuResult, nullptr);
    if (!g_menuSub || !eventEmit("vicehook.menu.tree", ("{\"id\":" + std::to_string(g_menuId) + "}").c_str())) return;
    for (ULONGLONG until = GetTickCount64() + 1000; g_menuAnswer.empty() && GetTickCount64() < until;) WAIT(0);
    if (g_menuAnswer.empty()) return print("ViceMenu didn't answer within 1 s: its own pages aren't listed", kDim);
    print(g_menuAnswer, kOk);
}

void luaRun(const std::string& line) {
    g_lua = LuaAnswer{};
    g_lua.id = g_luaNext++;
    std::string mod, err;
    const std::string json = consoleLuaPayload(line, g_lua.id, &mod, &err);
    if (json.empty()) return print(err, kErr);
    if (!g_luaSub) g_luaSub = eventSubscribe(reinterpret_cast<HMODULE>(&__ImageBase), "vicehook.lua.result", luaResult, nullptr);
    if (!g_luaSub || !eventEmit("vicehook.lua.run", json.c_str())) return print("lua: the event bus refused it", kErr);
    for (ULONGLONG until = GetTickCount64() + 5000; !g_lua.got && GetTickCount64() < until;) WAIT(0);
    if (!g_lua.got)
        return print("lua: no Lua host answered within 5 s (ViceLua.asi, or ViceMenu.asi with Lua mods on)", kErr);
    // a host that doesn't know "mod" runs the code in a fresh sandbox and says nothing of a mod: not what was asked
    if (!mod.empty() && g_lua.ok && !g_lua.inMod)
        return print("lua @" + mod + ": this Lua host doesn't run code in a mod; its answer came from a fresh sandbox", kErr);
    if (g_lua.out.empty()) print(g_lua.ok ? "ok" : "failed", g_lua.ok ? kOk : kErr);
    for (const std::string& l : g_lua.out) print(l, g_lua.ok ? kOk : kErr);
}

void run(const std::string& line) {
    print("> " + line, kDim);
    if (line[0] == '#') return print("noted in ViceConsole.log", kDim);
    std::vector<std::string> t = consoleTokens(line);
    if (t.empty()) return;
    std::string cmd = upper(t[0]);
    if (cmd == "HELP" || cmd == "?") return help();
    if (cmd == "CLEAR") return g_lines.clear();
    if (cmd == "PERF") {
        const std::string s = pluginTimesText();
        for (size_t a = 0, b; a < s.size(); a = b + 1) {
            b = s.find('\n', a);
            if (b == std::string::npos) b = s.size();
            print(s.substr(a, b - a), kOk);
        }
        return;
    }
    if (cmd == "TEXTURES") {  // textures [add STORE OFFSET STORED SIZE FILE | replace STORE KEY PNG | remove ID]: the storage swaps, for testing
        if (t.size() == 7 && upper(t[1]) == "ADD") {
            const std::string store = t[2];
            t.erase(t.begin() + 2);  // the rest as before: OFFSET STORED SIZE FILE
            std::vector<uint8_t> bytes(static_cast<size_t>(strtoull(t[4].c_str(), nullptr, 0)));
            FILE* f = nullptr;
            fopen_s(&f, t[5].c_str(), "rb");  // a test file (ANSI path)
            const size_t got = f ? fread(bytes.data(), 1, bytes.size(), f) : 0;
            if (f) fclose(f);
            if (bytes.empty() || got != bytes.size()) return print("textures add: " + t[5] + " doesn't hold " + t[4] + " bytes", kErr);
            const int id = textureSwapAdd(store.c_str(), strtoull(t[2].c_str(), nullptr, 0), static_cast<uint32_t>(strtoul(t[3].c_str(), nullptr, 0)),
                                          static_cast<uint32_t>(bytes.size()), bytes.data());
            return id ? print("textures: swap " + std::to_string(id) + " added", kOk) : print(texturesText(), kErr);
        }
        if (t.size() == 5 && upper(t[1]) == "REPLACE") {  // textures replace STORE KEY PNG: through vicerpf's texture encode
            const int id = textureReplace(t[2].c_str(), strtoull(t[3].c_str(), nullptr, 16), t[4].c_str());
            return id ? print("textures: replaced, id " + std::to_string(id), kOk) : print("textures replace: no swap (ViceHook.log says why)", kErr);
        }
        if (t.size() == 3 && upper(t[1]) == "REMOVE")
            return textureSwapRemove(atoi(t[2].c_str())) ? print("textures: swap removed", kOk) : print("textures: no such swap", kErr);
        return printLines(texturesText(), kOk, 1000);
    }
    if (cmd == "POOLS") {
        std::string s;
        const char* const names[] = {"peds", "vehicles", "objects"};
        for (int k = 0; k < 3; k++) {
            int used = 0, room = 0;
            s += std::string(k ? ", " : "") + names[k] + " " +
                 (poolCapacity(k, &used, &room) ? std::to_string(used) + "/" + std::to_string(room) : "unreadable");
        }
        return print(s, kOk);
    }
    if (cmd == "RELOAD") { requestReload(); return print("reloading the plugins", kOk); }
    if (cmd == "VIEW") return print(overlayViewText(), kOk);  // pads reach the game, or held and by what (test scripts)
    if (cmd == "WHERE") {
        print("mods folder: " + utf8(vhDir()), kOk);
        return print("log: " + utf8(vhDir() + L"\\ViceHook.log"), kOk);
    }
    if (cmd == "LOG") return logTail(t, line);
    if (cmd == "LUA") return luaRun(line);
    if (cmd == "MENU") return menuRun();
    if (cmd == "RPFMOD") return rpfmodCommand(t);
    if (cmd == "OVERLAYSHOT") { overlaySnapshot(); return print("the next overlay frame goes to ViceOverlay.png", kOk); }
    if (cmd == "PHONE") {  // the phone's screen (phoneScreenShow): `phone`, `phone show LAYER`, `phone hide`
        if (t.size() > 2 && t[1] == "show") return print(phoneScreenShow(atoi(t[2].c_str())) ? "that layer is the phone's screen" : "no hooks, or no such layer", kOk);
        if (t.size() > 1 && t[1] == "hide") return print(phoneScreenShow(0) ? "the game's own phone screen again" : "no hooks", kOk);
        return print(phoneScreenStatus(), kOk);
    }
    if (cmd == "FRAMESHOT")
        return frameShot() ? print("the next frame the game presents goes to ViceFrame.png", kOk)
                           : print("the swap chain's Present can't be hooked here", kErr);
    if (cmd == "PAD" || cmd == "KEY") {
        bool ok = false;
        const std::string r = pressCommand(t, &ok);
        return print(r, ok ? kOk : kErr);
    }
    if (cmd == "UNTRACE") return print(traceStop(), kOk);
    if (cmd == "TRACE") {
        if (t.size() == 1) return print(traceStatus(), kOk);
        if (upper(t[1]) == "COUNT") {
            uint64_t s = 10;
            if (t.size() > 2) parseInt(t[2], s);
            return print(traceCountStart(static_cast<int>(s)), kOk);
        }
        if (upper(t[1]) == "FIND") return print(traceFindStart({t.begin() + 2, t.end()}), kOk);
        for (size_t i = 1; i < t.size(); i++) print(traceNatives(t[i]), kOk);
        return;
    }
    if (cmd == "FIND") {
        if (t.size() < 2) return print("find what?", kErr);
        std::string w = upper(t[1]);
        size_t count, hits = 0;
        const NativeInfo* tab = nativeTable(&count);
        for (size_t i = 0; i < count; i++)
            if (strstr(tab[i].name, w.c_str()) && hits++ < 40) print(signature(&tab[i]));
        return print(std::to_string(hits) + " found" + (hits > 40 ? " (40 shown)" : ""), kDim);
    }
    if (cmd == "INFO") {
        if (t.size() < 2) return print("info on which native?", kErr);
        const NativeInfo* n = nativeByName(upper(t[1]));
        uint64_t id = n ? n->id : 0;
        if (!n && !parseInt(t[1], id)) return print("no native " + t[1], kErr);
        if (!n) n = nativeInfo(id);
        print(n ? signature(n) : "not in the NativeDB");
        char b[160];
        auto h = static_cast<uint8_t*>(nativeHandler(id));
        if (h && !nativeHooked(id))
            snprintf(b, sizeof(b), "id 0x%016llX, handler at game+0x%llX", static_cast<unsigned long long>(id),
                     static_cast<unsigned long long>(h - gameBase()));
        else
            snprintf(b, sizeof(b), "id 0x%016llX, %s", static_cast<unsigned long long>(id),
                     h ? "ViceHook's tick hook is on it" : "not in this game build");
        return print(b, kDim);
    }
    if (cmd == "PEEK") {  // memory behind a result: task objects, out-buffers
        uint64_t addr = 0, n = 64, two[2];
        uint64_t k = 0;
        if (t.size() > 1 && t[1][0] == '&' && (t[1].size() == 1 || parseInt(t[1].substr(1), k)) && k < 8)
            addr = reinterpret_cast<uint64_t>(g_scratch[k]);  // as it is: lookup would zero it
        else if (t.size() < 2 || !(parseInt(t[1], addr) || (t[1][0] == '$' && lookup(t[1], 'a', two) && (addr = two[0], true))))
            return print("peek 0x<address>|$n|&n [bytes]", kErr);
        if (t.size() > 2) parseInt(t[2], n);
        n = std::clamp<uint64_t>(n, 8, 512) & ~7ull;
        uint8_t buf[512];
        if (!readMem(addr, buf, n)) return print("not readable", kErr);
        for (uint64_t o = 0; o < n; o += 16) {
            char b[160];
            uint64_t q[2] = {};
            memcpy(q, buf + o, std::min<uint64_t>(16, n - o));
            snprintf(b, sizeof(b), "+%03llX  %016llX %016llX", static_cast<unsigned long long>(o),
                     static_cast<unsigned long long>(q[0]), static_cast<unsigned long long>(q[1]));
            print(b);
        }
        return;
    }
    if (cmd == "TASKTYPES") return taskTypes(t);
    if (cmd == "FLOW") {
        for (auto& l : flowCommand(t)) print(l.first, l.second ? kOk : kErr);
        return;
    }
    if (cmd == "CASH") {
        std::string e = storyCash();
        return print(e.empty() ? "the playercash cheat ran: +$250,000, as far as the carried cash has room" : e, e.empty() ? kOk : kErr);
    }
    if (cmd == "SPAWN") return spawn(t);
    if (cmd == "PIN") return pin(t);
    if (cmd == "UNPIN") return unpin(t);
    if (cmd == "BUNDLE") {
        std::string path, why;
        return supportBundleMake(&path, &why) ? print("support bundle: " + path, kOk) : print("support bundle failed: " + why, kErr);
    }
    if (cmd == "PLATE") {  // plate get $n | plate set $n TEXT   (_ stands for a space in TEXT)
        uint64_t cells[2] = {0, 0};
        std::string sub = t.size() > 1 ? t[1] : "";
        for (char& c : sub) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        if (t.size() < 3 || (sub != "GET" && sub != "SET") || !lookup(t[2], 'e', cells)) return print("plate get $n | plate set $n TEXT (_ for a space)", kErr);
        const Vehicle v{cells[0], cells[1]};
        if (sub == "GET") {
            char text[16];
            if (!vehiclePlateGet(v, text, sizeof(text))) return print("no plate object for that vehicle (yet)", kErr);
            return print(std::string("plate '") + text + "'", kOk);
        }
        if (t.size() < 4) return print("plate set $n TEXT", kErr);
        std::string text = t[3];
        for (char& c : text) if (c == '_') c = ' ';
        return print(vehiclePlateSet(v, text.c_str()) ? "plate text set" : "not set: the text isn't 1 to 8 of A-Z 0-9, or the plate is drawn already", kOk);
    }
    if (cmd == "UPDATES") {  // updates | updates yes | updates no | updates check   (typing yes or check is the player's ask)
        std::string sub = t.size() > 1 ? upper(t[1]) : "";
        if (sub == "YES" || sub == "NO") {
            updatesAnswer(sub == "YES");
            return print(sub == "YES" ? "update check on (ViceHook.ini [updates] check = 1)" : "update check off", kOk);
        }
        if (sub == "CHECK") return print(updatesCheck() ? "asking GitHub..." : "not started: the answer isn't yes, a pass is running, or the last one was under a minute ago", kOk);
        int requests = 0;
        const int st = updatesStatus(&requests), state = updatesState();
        print(std::string("update check: ") + (state == 1 ? "on" : state == 0 ? "off" : "not asked yet") + ", " +
                  (st == 0 ? "no pass yet" : st == 1 ? "running" : "done") + ", " + std::to_string(requests) + " requests since start", kOk);
        VhUpdate list[16];
        const int n = updatesList(list, 16);
        for (int i = 0; i < n && i < 16; i++)
            print(std::string(list[i].name) + " " + list[i].current + ": " + (!list[i].answered ? "no answer" : list[i].newer ? std::string(list[i].latest) + " is out, " + (list[i].file[0] ? list[i].file : "no release file") + " sha256 " + (list[i].sha256[0] ? list[i].sha256 : "unknown") : "the latest"), kDim);
        return;
    }
    if (cmd == "PART") {  // part list|fits|add|remove $n [HEXID], part value HEXID FIELD(hex)   (a vehicle's parts, W24)
        std::string sub = t.size() > 1 ? upper(t[1]) : "";
        if (sub == "VALUE" && t.size() >= 4) {
            float v = 0;
            const uint32_t id = static_cast<uint32_t>(strtoul(t[2].c_str(), nullptr, 16)), field = static_cast<uint32_t>(strtoul(t[3].c_str(), nullptr, 16));
            return print(vehiclePartValue(id, field, &v) ? "value " + std::to_string(v) : "no such value", vehiclePartValue(id, field, &v) ? kOk : kErr);
        }
        uint64_t cells[2] = {0, 0};
        if (t.size() < 3 || (sub != "LIST" && sub != "FITS" && sub != "ADD" && sub != "REMOVE") || !lookup(t[2], 'e', cells))
            return print("part list|fits|add|remove $n [HEXID]   part value HEXID FIELDHEX", kErr);
        const Vehicle v{cells[0], cells[1]};
        if (sub == "LIST") {
            uint32_t ids[512];
            const int n = getVehicleParts(v, ids, 512);
            std::string line = std::to_string(n) + " parts:";
            for (int i = 0; i < n && i < 512; i++) {
                char b[16];
                snprintf(b, sizeof(b), " %08x", ids[i]);
                line += b;
            }
            return print(line, n < 0 ? kErr : kOk);
        }
        if (t.size() < 4) return print("part " + t[1] + " $n HEXID", kErr);
        const uint32_t id = static_cast<uint32_t>(strtoul(t[3].c_str(), nullptr, 16));
        if (sub == "FITS") return print("fits " + std::to_string(vehicleModFits(v, id)) + " (1 yes, 0 not in this model's list, -1 can't tell)", kOk);
        const BOOL ok = sub == "ADD" ? addVehiclePart(v, id) : removeVehiclePart(v, id);
        return print(ok ? "done" : "refused", ok ? kOk : kErr);
    }
    if (cmd == "MONEY") return money();
    if (cmd == "CALL") {
        uint64_t id;
        if (t.size() < 2 || !parseInt(t[1], id)) return print("call 0x<id> cells...", kErr);
        std::string params(t.size() - 2, 'a');
        char name[24];
        snprintf(name, sizeof(name), "0x%016llX", static_cast<unsigned long long>(id));
        return callNative(id, name, params.c_str(), "c4", t, 2);
    }
    const NativeInfo* n = nativeByName(cmd);
    if (!n) return print("no native or command " + t[0] + " (help lists the commands)", kErr);
    callNative(n->id, n->name, n->params, n->ret, t, 1);
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
constexpr float kH = 0.46f, kLine = 0.0215f, kTs = 0.0165f;

void draw() {
    drawRect(0, 0, 1, kH, 0x0B0E14F0);
    drawRect(0, kH, 1, 0.003f, kAccent);
    drawText("VICEHOOK CONSOLE", 0.01f, 0.008f, 0.016f, kAccent, 0);
    const std::string keys = "help lists the commands   Tab completes   Up/Down history   PgUp/PgDn scroll   " +
                             hookKeyText(VH_KEY_CONSOLE) + " or Esc closes";
    drawText(keys.c_str(), 0.99f, 0.008f, 0.014f, kDim, 2);
    int rows = static_cast<int>((kH - 0.085f) / kLine);
    int last = static_cast<int>(g_lines.size()) - g_scroll;
    int first = std::max(0, last - rows);
    float y = 0.036f;
    for (int i = first; i < last; i++, y += kLine) drawText(g_lines[i].text.c_str(), 0.01f, y, kTs, g_lines[i].rgba, 0);

    float iy = kH - 0.036f;
    drawRect(0, iy - 0.004f, 1, 0.034f, 0x05070BFF);
    std::string shown = "> " + g_input.substr(0, g_cursor) + "|" + g_input.substr(g_cursor);
    drawText(shown.c_str(), 0.01f, iy, 0.018f, kText, 0);

    std::vector<std::string> t = consoleTokens(g_input);
    if (!t.empty())
        if (const NativeInfo* n = nativeByName(upper(t[0]))) {
            std::string s = signature(n);
            drawText(s.c_str(), 0.99f, iy - 0.026f, kTs, kOk, 2);
        }
    float sy = kH + 0.006f;
    for (auto* n : g_suggest) {
        drawRect(0, sy, 0.62f, kLine + 0.004f, 0x0B0E14F0);
        std::string s = signature(n);
        drawText(s.c_str(), 0.01f, sy + 0.002f, kTs, n == g_suggest.front() ? kText : kDim, 0);
        sy += kLine + 0.004f;
    }
}

// ViceConsole.run beside ViceHook.dll: its lines run whenever the file changes, as if typed, for
// scripted tests and experiments. "wait MS" pauses between lines. Output goes to ViceConsole.log.
FILETIME g_runStamp;
ULONGLONG g_runCheck, g_runResume;
std::vector<std::string> g_runLines;

void runFile() {
    ULONGLONG now = GetTickCount64();
    if (now >= g_runCheck) {
        g_runCheck = now + 500;
        WIN32_FILE_ATTRIBUTE_DATA a;
        std::wstring path = vhDir() + L"\\ViceConsole.run";
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a) &&
            CompareFileTime(&a.ftLastWriteTime, &g_runStamp) != 0) {
            g_runStamp = a.ftLastWriteTime;
            g_runLines.clear();
            g_runResume = 0;
            if (FILE* f = _wfsopen(path.c_str(), L"r", _SH_DENYNO)) {
                char b[1024];
                std::string l;
                auto add = [&] {
                    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
                    if (!l.empty()) g_runLines.push_back(l);
                    l.clear();
                };
                while (fgets(b, sizeof(b), f)) {
                    l += b;
                    if (!l.empty() && l.back() == '\n') add();  // else the line is longer than b (or the last one): read on
                }
                add();
                fclose(f);
            }
            record("ViceConsole.run changed: " + std::to_string(g_runLines.size()) + " lines");
        }
    }
    while (!g_runLines.empty() && now >= g_runResume) {
        std::string l = g_runLines.front();
        g_runLines.erase(g_runLines.begin());
        std::vector<std::string> t = consoleTokens(l);
        uint64_t ms = 0;
        if (t.size() == 2 && upper(t[0]) == "WAIT" && parseInt(t[1], ms)) {
            g_runResume = now + ms;
            record("> " + l);
            return;
        }
        run(l);
    }
}

void consoleMain() {
    print("ViceHook console: type help. Calls and results also go to ViceConsole.log.", kDim);
    for (;;) {
        pipeRun();  // the control pipe's lines, in this script so natives work: the console open or not
        runFile();
        if (g_open) {
            repeatKeys();
            while (!g_queue.empty()) {
                std::string line = g_queue.front();
                g_queue.erase(g_queue.begin());
                run(line);
            }
            draw();
            blockGameInput(VH_BLOCK_KEYBOARD);
        }
        WAIT(0);
    }
}

}  // namespace

void consoleStart() { scriptRegister(reinterpret_cast<HMODULE>(&__ImageBase), consoleMain); }
bool consoleOpen() { return g_open; }
void consoleToggle() {
    g_open = !g_open;
    g_repeatVk = 0;
}
bool consolePress(const std::string& line, std::string* text, bool* ok) {
    const std::vector<std::string> t = consoleTokens(line);
    if (t.size() == 1 && upper(t[0]) == "VIEW") return *text = overlayViewText(), *ok = true, true;  // window state only, any thread
    if (t.empty() || (upper(t[0]) != "PAD" && upper(t[0]) != "KEY")) return false;
    *text = pressCommand(t, ok);
    return true;
}

std::vector<std::pair<std::string, bool>> consoleRunCaptured(const std::string& line) {
    std::vector<std::pair<std::string, bool>> out;
    g_capture = &out;
    run(line);
    g_capture = nullptr;
    if (!out.empty() && out.front().first == "> " + line) out.erase(out.begin());  // the echo of the line itself
    return out;
}

void consolePrint(const std::string& line) {
    print(line, kOk);
}

void consoleKey(int vk) {
    bool repeats = vk != VK_RETURN && vk != VK_ESCAPE && vk != VK_TAB && vk != VK_UP && vk != VK_DOWN &&
                   !(vk >= VK_SHIFT && vk <= VK_MENU) && !(vk >= VK_LSHIFT && vk <= VK_RMENU);
    if (repeats) {
        g_repeatVk = vk;
        g_repeatAt = GetTickCount64() + 400;
    }
    edit(vk);
}

std::string formatCells(const char* types, const uint64_t* cells, int count) {
    std::string out;
    auto sep = [&] { if (!out.empty()) out += ", "; };
    int need = 0;
    if (*types != 'c')
        for (const char* p = types; *p; p++) need += *p == 'e' || *p == 'v' ? 2 : 1;
    if (*types == 'c' || need != count) {  // no types, or they don't match the cells: raw
        for (int i = 0; i < count; i++) sep(), out += anyCell(cells[i]);
        return out;
    }
    char b[96];
    int i = 0;
    for (const char* p = types; *p; p++) {
        sep();
        uint64_t c = cells[i];
        float f;
        auto lo = static_cast<uint32_t>(c);
        memcpy(&f, &lo, 4);
        switch (*p) {
            case 'i': snprintf(b, sizeof(b), "%d", static_cast<int32_t>(lo)); out += b; break;
            case 'h':  // model keys are 64-bit: show the high half when there is one
                if (c >> 32) snprintf(b, sizeof(b), "0x%016llX", static_cast<unsigned long long>(c));
                else snprintf(b, sizeof(b), "0x%08X", lo);
                out += b;
                break;
            case 'f': snprintf(b, sizeof(b), "%g", f); out += b; break;
            case 'b': out += (c & 0xFF) ? "true" : "false"; break;
            case 'e':
                if (!c && !cells[i + 1]) out += "none";
                else snprintf(b, sizeof(b), "entity %llx:%llx", static_cast<unsigned long long>(c),
                              static_cast<unsigned long long>(cells[i + 1])), out += b;
                break;
            case 'v': {
                float v[4];
                memcpy(v, cells + i, 16);
                snprintf(b, sizeof(b), "(%.2f, %.2f, %.2f)", v[0], v[1], v[2]);
                out += b;
                break;
            }
            default: out += anyCell(c);
        }
        i += *p == 'e' || *p == 'v' ? 2 : 1;
    }
    return out;
}

std::vector<std::string> consoleTokens(const std::string& line) {
    std::vector<std::string> t;
    std::string cur;
    bool inQuote = false;
    for (char c : line) {
        if (inQuote) {
            cur += c;
            if (c == '"') inQuote = false;
        } else if (c == '"') {
            cur += c;
            inQuote = true;
        } else if (c == ' ' || c == ',' || c == '(' || c == ')' || c == '\t') {
            if (!cur.empty()) t.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) t.push_back(cur);
    return t;
}

bool consoleArgs(const char* params, const std::vector<std::string>& args, size_t first,
                 const std::function<bool(const std::string&, char, uint64_t[2])>& lookup,
                 std::vector<uint64_t>& cells, std::string& error) {
    size_t a = first;
    for (const char* p = params; *p; p++) {
        if (a >= args.size()) {
            error = "missing argument " + std::to_string(p - params + 1) + " (" + typeName(*p) + "); expected " +
                    std::to_string(strlen(params)) + " arguments";
            return false;
        }
        const std::string& w = args[a];
        uint64_t two[2] = {0, 0}, v = 0;
        float f;
        bool ok = true;
        switch (*p) {
            case 'i':
            case 'h':
                if (quoted(w)) v = joaat(w.substr(1, w.size() - 2));
                else if (!parseInt(w, v) && !parseBool(w, v)) ok = lookup(w, *p, two), v = two[0];
                // A 32-bit value in its cell, as the SDK pushes it; a hash wider than that is a 64-bit model key.
                cells.push_back(*p == 'h' && (v >> 32) && w[0] != '-' ? v : static_cast<uint32_t>(v));
                break;
            case 'f':
                if (!parseFloat(w, f)) { ok = false; break; }
                cells.push_back(floatCell(f));
                break;
            case 'b':
                if (!parseBool(w, v) && !parseInt(w, v)) ok = lookup(w, *p, two), v = two[0];
                cells.push_back(v ? 1 : 0);
                break;
            case 'e': {
                std::string u = upper(w);
                size_t colon = w.find(':');
                if (u == "0" || u == "NULL" || u == "NONE") {
                } else if (colon != std::string::npos) {
                    two[0] = strtoull(w.substr(0, colon).c_str(), nullptr, 16);
                    two[1] = strtoull(w.substr(colon + 1).c_str(), nullptr, 16);
                } else {
                    ok = lookup(w, *p, two);
                }
                cells.push_back(two[0]);
                cells.push_back(two[1]);
                break;
            }
            case 'v': {
                if (lookup(w, *p, two)) {
                    cells.push_back(two[0]);
                    cells.push_back(two[1]);
                    break;
                }
                float xyz[4] = {0, 0, 0, 0};
                for (int k = 0; k < 3 && ok; k++) ok = a + k < args.size() && parseFloat(args[a + k], xyz[k]);
                if (!ok) { error = "argument " + std::to_string(p - params + 1) + " is a vector3: x y z, here or $n"; return false; }
                a += 2;
                memcpy(two, xyz, 16);
                cells.push_back(two[0]);
                cells.push_back(two[1]);
                break;
            }
            default:  // any
                if (quoted(w)) v = joaat(w.substr(1, w.size() - 2));
                else if ((w.find('.') != std::string::npos || w.back() == 'f' || w.back() == 'F') &&
                         w.find("0x") != 0 && parseFloat(w, f)) v = floatCell(f);
                else if (!parseInt(w, v) && !parseBool(w, v)) ok = lookup(w, *p, two), v = two[0];
                cells.push_back(v);
        }
        if (!ok) {
            error = "argument " + std::to_string(p - params + 1) + " (" + typeName(*p) + "): can't read " + w;
            return false;
        }
        a++;
    }
    if (a < args.size()) {
        error = "too many arguments: expected " + std::to_string(strlen(params));
        return false;
    }
    return true;
}
