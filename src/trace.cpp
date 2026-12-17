// The native call tracer: logs the game's own calls to chosen natives (their
// arguments, results and the calling script thread) to ViceTrace.log, or counts
// every native's calls for a few seconds. Calls made by ViceHook and plugins
// are left out (t_ours).
//
// Each traced handler is detoured to a small thunk that loads the native's slot
// into rdx and jumps to traceEntry(ctx, slot); handlers take only rcx. Hooks are
// disabled when tracing stops, never removed, and slots and thunks are never
// freed: a game thread may still be inside one.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "MinHook.h"
#include "core.h"
#include "../sdk/inc/main.h"

namespace {

struct Slot {
    uint64_t id;
    const NativeInfo* info;  // null when the id is not in the NativeDB
    Handler orig = nullptr;
    void* target = nullptr;
    std::atomic<bool> on{false};  // traced (game threads read it: the save hold below)
    std::atomic<int64_t> calls{0};
    std::atomic<int> logged{0};
    std::atomic<NativeWatcher> watch[4]{};  // nativeWatch: plugins' watchers, set on the script thread
    std::atomic<int> watchers{0};
    std::mutex seenLock;
    std::unordered_set<uint64_t> seen;
};

constexpr int kMaxLines = 40;         // distinct calls logged per native per trace
constexpr size_t kMaxTraced = 1000;   // natives at once with arguments logged
constexpr size_t kThunkBytes = 32, kThunkArea = 1 << 18;
constexpr uint64_t kThisThread = 0x9410969FAAADA3CBull;  // GET_ID_OF_THIS_THREAD

std::unordered_map<uint64_t, Slot*> g_slots;  // script thread only
uint8_t* g_thunks;
size_t g_thunkUsed;
std::atomic<bool> g_countOnly{false};
ULONGLONG g_countStart, g_countEnd;
std::mutex g_fileLock;
FILE* g_file;

// holdGameSaves: the game scripts' save calls, held while a plugin asks: _QUEUE_SAVEGAME_OPERATION ops 0 and 1
// (bits 0 and 1) and _0xC558FB942845F764, the free-roam autosave that writes SARC0015 (bit 2; docs/research/
// player-model.md). Their hooks, made on the first hold, stay on (tracing or untracing them leaves them on); a call
// held sets its bit and is made again by releaseHeldSaves at the end of the first tick the hold is off.
constexpr uint64_t kQueueSave = 0x25B9A814D864F969ull, kAutosave = 0xC558FB942845F764ull;
constexpr uint32_t kAutosaveBit = 4;
std::atomic<Slot*> g_saveSlot{nullptr}, g_autoSlot{nullptr};
bool g_saveHooksTried;                  // script thread only: not tried again
std::atomic<ULONGLONG> g_holdUntil{0};  // GetTickCount64 time the hold lapses
std::atomic<uint32_t> g_heldOps{0};     // the bits above: a game script asked for that save while held
ULONGLONG g_refusedSince;               // tick thread: when the game first refused a held save made again
DWORD g_giveUpMs = 10000;               // after that long it is dropped

void writeLine(const std::string& s) {
    std::lock_guard<std::mutex> lock(g_fileLock);
    if (!g_file) {
        g_file = _wfsopen((vhDir() + L"\\ViceTrace.log").c_str(), L"a", _SH_DENYNO);
        if (!g_file) return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_file, "[%02d:%02d:%02d.%03d] %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, s.c_str());
    fflush(g_file);
}

int64_t thisThread() {
    auto h = reinterpret_cast<Handler>(nativeHandler(kThisThread));
    if (!h) return -1;
    uint64_t ret[4] = {};
    NativeContext c{nullptr, ret, 0, 1};
    bool was = t_ours;
    t_ours = true;  // in case GET_ID_OF_THIS_THREAD is traced too
    h(&c);
    t_ours = was;
    return static_cast<int32_t>(ret[0]);
}

const char* nameOf(const Slot* s, char* buf) {
    if (s->info) return s->info->name;
    snprintf(buf, 24, "_0x%016llX", static_cast<unsigned long long>(s->id));
    return buf;
}

uint64_t taskTypeHash(uint64_t task);

// The 4 cells a pointer argument points to (as many as the console shows of its & buffers); false when not readable.
constexpr int kBehind = 4;
bool readBehind(uint64_t p, uint64_t* out) {
    if (p < 0x10000 || p > 0x7FFFFFFEFFFFull) return false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(p), kBehind * sizeof(uint64_t));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void logCall(Slot* s, const uint64_t* args, int n, const uint64_t* ret) {
    int rc = s->info ? cellsOf(s->info->ret) : 1;
    uint64_t h = 1469598103934665603ull;  // FNV-1a over the argument and result cells
    auto mix = [&](uint64_t v) { for (int i = 0; i < 8; i++, v >>= 8) h = (h ^ (v & 0xFF)) * 1099511628211ull; };
    // What each 'a' (any) argument points to after the call, for natives that fill a buffer. It is shown, and it is
    // what makes the call distinct in place of the pointer: a script's buffer moves, what the native wrote is the news.
    uint64_t behind[32][kBehind];  // formatted only once the call is known to be new: this runs on the game's threads
    bool pointer[32] = {};
    int cell = 0;
    for (const char* p = s->info ? s->info->params : ""; *p && cell < n; cell += *p == 'e' || *p == 'v' ? 2 : 1, p++) {
        if (*p != 'a' || cell >= 32 || !readBehind(args[cell], behind[cell])) continue;
        pointer[cell] = true;
        for (uint64_t v : behind[cell]) mix(v);
    }
    for (int i = 0; i < n; i++)
        if (!pointer[i]) mix(args[i]);
    for (int i = 0; i < rc; i++) mix(ret[i]);
    {
        std::lock_guard<std::mutex> lock(s->seenLock);
        if (!s->seen.insert(h).second) return;
    }
    if (s->logged.fetch_add(1) >= kMaxLines) return;
    char name[24];
    std::string line = "thread " + std::to_string(thisThread()) + "  " + nameOf(s, name) + "(" +
                       formatCells(s->info ? s->info->params : "", args, n) + ")";
    if (rc) line += " -> " + formatCells(s->info ? s->info->ret : "a", ret, rc);
    for (int i = 0; i < n && i < 32; i++)
        if (pointer[i]) line += "  *arg" + std::to_string(i) + " = " + formatCells("c", behind[i], kBehind);
    if (rc && strstr(nameOf(s, name), "_ASYNC")) {  // the task's type, to find the same type's token from another program
        uint64_t hash = taskTypeHash(ret[0]);
        char b[48];
        snprintf(b, sizeof(b), "  task type 0x%016llX", static_cast<unsigned long long>(hash));
        if (hash) line += b;
    }
    if (s->logged.load() == kMaxLines) line += "  [no more distinct calls logged for this native]";
    writeLine(line);
}

// A task object's type hash: its +0x00 is the type record, whose +0x10 is the hash. 0 when not readable.
uint64_t taskTypeHash(uint64_t task) {
    if (task < 0x10000 || task > 0x7FFFFFFEFFFFull) return 0;
    __try {
        uint64_t rec = *reinterpret_cast<uint64_t*>(task);
        if (rec < 0x10000 || rec > 0x7FFFFFFEFFFFull) return 0;
        return *reinterpret_cast<uint64_t*>(rec + 0x10);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// "trace find": every native is hooked and a call is logged when an argument, a result, or the u32 an argument
// points to after the call equals a watched value (low 32 bits), to learn what game scripts do with an id.
std::vector<uint32_t> g_find;
std::atomic<int> g_findLines{0};
constexpr int kMaxFindLines = 6000;

bool readU32(uint64_t p, uint32_t& out) {
    if (p < 0x10000 || p > 0x7FFFFFFEFFFFull) return false;
    __try {
        out = *reinterpret_cast<const uint32_t*>(p);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void findCheck(Slot* s, const uint64_t* args, int n, const uint64_t* ret) {
    auto hit = [](uint64_t v) { return std::binary_search(g_find.begin(), g_find.end(), static_cast<uint32_t>(v)); };
    std::string why;
    char b[40];
    for (int i = 0; i < n; i++) {
        uint32_t d;
        if (hit(args[i])) snprintf(b, sizeof(b), " arg%d", i), why += b;
        else if (readU32(args[i], d) && hit(d)) snprintf(b, sizeof(b), " *arg%d=%08X", i, d), why += b;
    }
    if (ret && hit(ret[0])) why += " ret";  // void natives have no result buffer
    if (why.empty() || g_findLines.load() >= kMaxFindLines) return;
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { for (int i = 0; i < 8; i++, v >>= 8) h = (h ^ (v & 0xFF)) * 1099511628211ull; };
    for (int i = 0; i < n; i++) mix(args[i]);
    {
        std::lock_guard<std::mutex> lock(s->seenLock);
        if (!s->seen.insert(h).second) return;
    }
    g_findLines++;
    char name[24];
    writeLine("find" + why + "  thread " + std::to_string(thisThread()) + "  " + nameOf(s, name) + "(" +
              formatCells(s->info ? s->info->params : "", args, n) + ")" +
              (ret ? " -> " + formatCells(s->info ? s->info->ret : "a", ret, 1) : std::string()));
}

void traced(NativeContext* ctx, Slot* s) {
    bool autosave = s == g_autoSlot.load();
    if (autosave || s == g_saveSlot.load()) {
        // the queue's ops above 1 are refused by the game: they go through
        uint32_t bit = autosave ? kAutosaveBit : ctx->argc >= 1 && ctx->args[0] <= 1 ? 1u << ctx->args[0] : 0;
        if (bit && GetTickCount64() < g_holdUntil.load()) {
            g_heldOps.fetch_or(bit);
            ctx->ret[0] = 1;  // "queued": every script call drops the result anyway
            return;
        }
    }
    if (!s->on) return s->orig(ctx);  // held or watched only, not traced
    if (!g_find.empty()) {
        uint64_t args[32];
        int n = std::min<int>(ctx->argc, 32);
        if (n > 0) memcpy(args, ctx->args, n * sizeof(uint64_t));
        s->orig(ctx);
        findCheck(s, args, n, ctx->ret);
        return;
    }
    if (g_countOnly.load(std::memory_order_relaxed)) {
        s->orig(ctx);
        s->calls.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    uint64_t args[32];
    int n = std::min<int>(ctx->argc, 32);
    if (n > 0) memcpy(args, ctx->args, n * sizeof(uint64_t));
    s->orig(ctx);
    s->calls.fetch_add(1, std::memory_order_relaxed);
    if (s->logged.load(std::memory_order_relaxed) < kMaxLines) logCall(s, args, n, ctx->ret);
}

std::atomic<int> g_inWatch{0};  // game threads inside a watcher: a reload waits for them

// False when the watcher faulted.
bool callWatcher(NativeWatcher w, uint64_t id, const uint64_t* args, int n, const uint64_t* ret) {
    __try {
        w(id, args, n, ret);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void traceEntry(NativeContext* ctx, Slot* s) {
    if (ctx->argc < 0 || t_ours) return s->orig(ctx);
    if (!s->watchers.load(std::memory_order_relaxed)) return traced(ctx, s);
    uint64_t args[32];  // as passed: the handler may write over ctx->args
    int n = std::min<int>(ctx->argc, 32);
    if (n > 0) memcpy(args, ctx->args, n * sizeof(uint64_t));
    traced(ctx, s);
    g_inWatch++;
    for (auto& w : s->watch) {
        NativeWatcher f = w.load();
        // A watcher that faults is dropped, as the cutoff stops a faulting native: it would fault on every call.
        if (f && !callWatcher(f, s->id, args, n, ctx->ret) && w.compare_exchange_strong(f, nullptr)) {
            s->watchers--;
            vhLog("nativeWatch: the watcher at %p of %016llX faulted: dropped", reinterpret_cast<void*>(f),
                  static_cast<unsigned long long>(s->id));
            HMODULE m = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(f), &m);
            pluginFaultLater(m);
        }
    }
    g_inWatch--;
}

void* makeThunk(Slot* s) {
    if (!g_thunks)
        g_thunks = static_cast<uint8_t*>(VirtualAlloc(nullptr, kThunkArea, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_thunks || g_thunkUsed + kThunkBytes > kThunkArea) return nullptr;
    uint8_t* t = g_thunks + g_thunkUsed;
    g_thunkUsed += kThunkBytes;
    void* entry = reinterpret_cast<void*>(&traceEntry);
    t[0] = 0x48, t[1] = 0xBA;  // mov rdx, slot
    memcpy(t + 2, &s, 8);
    t[10] = 0x48, t[11] = 0xB8;  // mov rax, traceEntry
    memcpy(t + 12, &entry, 8);
    t[20] = 0xFF, t[21] = 0xE0;  // jmp rax
    FlushInstructionCache(GetCurrentProcess(), t, kThunkBytes);
    return t;
}

// The slot of a native, its hook created (not enabled); null when it can't be hooked.
Slot* slotOf(uint64_t id) {
    auto it = g_slots.find(id);
    if (it != g_slots.end()) return it->second;
    void* target = nativeHandler(id);
    if (!target || nativeHooked(id)) return nullptr;  // PLAYER_PED_ID carries the tick
    auto s = new Slot;
    s->id = id;
    s->info = nativeInfo(id);
    s->target = target;
    void* thunk = makeThunk(s);
    void* tramp = nullptr;
    if (!thunk || MH_CreateHook(target, thunk, &tramp) != MH_OK) {
        delete s;  // its thunk, if any, is never jumped to
        return nullptr;
    }
    s->orig = reinterpret_cast<Handler>(tramp);
    g_slots[id] = s;
    return s;
}

size_t traced() {
    size_t n = 0;
    for (auto& [id, s] : g_slots) n += s->on;
    return n;
}

std::string countReport() {
    double secs = std::max<ULONGLONG>(1, GetTickCount64() - g_countStart) / 1000.0;
    std::vector<Slot*> v;
    int64_t total = 0;
    for (auto& [id, s] : g_slots)
        if (int64_t c = s->calls.load()) { v.push_back(s); total += c; }
    std::sort(v.begin(), v.end(), [](Slot* a, Slot* b) { return a->calls.load() > b->calls.load(); });
    char b[160];
    snprintf(b, sizeof(b), "count over %.1f s: %lld calls by game scripts to %zu natives (ours left out)", secs,
             static_cast<long long>(total), v.size());
    writeLine(b);
    for (auto s : v) {
        char name[24];
        char line[160];
        snprintf(line, sizeof(line), "%12lld  %10.1f/s  %s", static_cast<long long>(s->calls.load()),
                 s->calls.load() / secs, nameOf(s, name));
        writeLine(line);
    }
    std::string out = b;
    out += "; the list is in ViceTrace.log";
    return out;
}

}  // namespace

std::string traceNatives(const std::string& pattern) {
    if (g_countOnly) return "a count is running; untrace first";
    std::vector<uint64_t> ids;
    if (pattern.size() > 2 && pattern[0] == '0' && (pattern[1] == 'x' || pattern[1] == 'X')) {
        ids.push_back(strtoull(pattern.c_str(), nullptr, 16));
    } else {
        std::string p = pattern;
        for (auto& c : p) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        bool prefix = !p.empty() && p.back() == '*';
        if (prefix) p.pop_back();
        size_t count;
        const NativeInfo* t = nativeTable(&count);
        for (size_t i = 0; i < count; i++)
            if (prefix ? strncmp(t[i].name, p.c_str(), p.size()) == 0 : p == t[i].name) ids.push_back(t[i].id);
    }
    if (ids.empty()) return "no native matches " + pattern;
    size_t added = 0, skipped = 0;
    for (uint64_t id : ids) {
        if (traced() + added >= kMaxTraced) { skipped++; continue; }
        Slot* s = slotOf(id);
        if (!s) { skipped++; continue; }
        if (s->on) continue;
        s->logged = 0;
        s->calls = 0;
        {
            std::lock_guard<std::mutex> lock(s->seenLock);
            s->seen.clear();
        }
        MH_QueueEnableHook(s->target);
        s->on = true;
        added++;
    }
    if (added && MH_ApplyQueued() != MH_OK) return "hooking failed";
    if (added) writeLine("trace on: " + pattern);
    std::string r = "tracing " + std::to_string(traced()) + " natives (+" + std::to_string(added) + ") into ViceTrace.log";
    if (skipped) r += "; " + std::to_string(skipped) + " skipped (not bound, the tick's own hook, or over " +
                      std::to_string(kMaxTraced) + ")";
    return r;
}

std::string traceCountStart(int seconds) {
    if (traced()) traceStop();
    seconds = std::clamp(seconds, 1, 300);
    size_t count, hooked = 0;
    const NativeInfo* t = nativeTable(&count);
    g_countOnly = true;
    for (size_t i = 0; i < count; i++) {
        Slot* s = slotOf(t[i].id);
        if (!s) continue;
        s->calls = 0;
        MH_QueueEnableHook(s->target);
        s->on = true;
        hooked++;
    }
    if (MH_ApplyQueued() != MH_OK) {
        g_countOnly = false;
        return "hooking failed";
    }
    g_countStart = GetTickCount64();
    g_countEnd = g_countStart + seconds * 1000ull;
    return "counting calls to " + std::to_string(hooked) + " natives for " + std::to_string(seconds) + " s";
}

std::string traceFindStart(const std::vector<std::string>& values) {
    if (traced()) traceStop();
    std::vector<uint32_t> v;
    for (auto& s : values) {
        if (!s.empty() && s[0] == '@') {  // @file: whitespace-separated values beside ViceHook.dll
            std::wstring path = vhDir() + L"\\" + std::wstring(s.begin() + 1, s.end());
            if (FILE* f = _wfsopen(path.c_str(), L"r", _SH_DENYNO)) {
                char b[64];
                while (fscanf_s(f, "%63s", b, static_cast<unsigned>(sizeof(b))) == 1) v.push_back(static_cast<uint32_t>(strtoull(b, nullptr, 0)));
                fclose(f);
            }
        } else {
            v.push_back(static_cast<uint32_t>(strtoull(s.c_str(), nullptr, 0)));
        }
    }
    if (v.empty()) return "trace find VALUE...   (u32 ids to watch for)";
    size_t count, hooked = 0;
    const NativeInfo* t = nativeTable(&count);
    for (size_t i = 0; i < count; i++) {
        Slot* s = slotOf(t[i].id);
        if (!s) continue;
        std::lock_guard<std::mutex> lock(s->seenLock);
        s->seen.clear();
    }
    std::sort(v.begin(), v.end());
    g_find = v;  // set before hooks go live; the script thread only reads it (sorted for binary_search)
    g_findLines = 0;
    for (size_t i = 0; i < count; i++) {
        Slot* s = slotOf(t[i].id);
        if (!s) continue;
        MH_QueueEnableHook(s->target);
        s->on = true;
        hooked++;
    }
    if (MH_ApplyQueued() != MH_OK) {
        g_find.clear();
        return "hooking failed";
    }
    writeLine("trace find on: " + std::to_string(v.size()) + " values over " + std::to_string(hooked) + " natives");
    return "watching " + std::to_string(hooked) + " natives for " + std::to_string(v.size()) + " values into ViceTrace.log";
}

std::string traceStop() {
    Slot *keep = g_saveSlot.load(), *keepAuto = g_autoSlot.load();  // the save hold's hooks stay on
    if (!g_find.empty()) {
        for (auto& [id, s] : g_slots)
            if (s->on) {
                if (s != keep && s != keepAuto && !s->watchers) MH_QueueDisableHook(s->target);
                s->on = false;
            }
        MH_ApplyQueued();
        g_find.clear();
        return "find off: " + std::to_string(g_findLines.load()) + " calls logged";
    }
    std::vector<Slot*> on;
    for (auto& [id, s] : g_slots)
        if (s->on) {
            if (s != keep && s != keepAuto && !s->watchers) MH_QueueDisableHook(s->target);
            on.push_back(s);
        }
    if (on.empty()) return "nothing is traced";
    MH_ApplyQueued();
    for (auto s : on) s->on = false;
    if (g_countOnly.exchange(false)) return countReport();
    for (auto s : on) {
        char name[24];
        char b[160];
        snprintf(b, sizeof(b), "trace off: %s called %lld times, %d distinct calls logged", nameOf(s, name),
                 static_cast<long long>(s->calls.load()), std::min(s->logged.load(), kMaxLines));
        writeLine(b);
    }
    return "stopped tracing " + std::to_string(on.size()) + " natives; totals are in ViceTrace.log";
}

std::string traceStatus() {
    if (g_countOnly) {
        auto left = g_countEnd > GetTickCount64() ? (g_countEnd - GetTickCount64()) / 1000 : 0;
        return "counting every native, " + std::to_string(left) + " s left";
    }
    size_t n = traced();
    return n ? "tracing " + std::to_string(n) + " natives into ViceTrace.log" : "nothing is traced";
}

// The saves a game script asked for while they were held, made now that the hold is off. One the game refuses (a save
// still being written, saving blocked) is tried again each tick, and dropped after g_giveUpMs: the game's scripts ask
// again (free roam autosaves at least every 5 minutes).
void releaseHeldSaves() {
    uint32_t held = g_heldOps.load();
    ULONGLONG now = GetTickCount64();
    if (!held || now < g_holdUntil.load()) return;
    for (uint32_t bit = 1; bit <= kAutosaveBit; bit <<= 1) {
        Slot* s = (bit == kAutosaveBit ? g_autoSlot : g_saveSlot).load();
        if (!(held & bit) || !s) continue;
        uint64_t args[1] = {bit >> 1}, ret[4] = {};  // op 0 or 1; the autosave takes no argument
        NativeContext ctx{args, ret, bit == kAutosaveBit ? 0 : 1, 1};
        s->orig(&ctx);
        if (!(ret[0] & 0xFF)) continue;
        g_heldOps.fetch_and(~bit);
        if (bit == kAutosaveBit) vhLog("saves: the autosave the game asked for is queued");
        else vhLog("saves: the save the game asked for (op %u) is queued", bit >> 1);
    }
    held = g_heldOps.load();
    if (!held) g_refusedSince = 0;
    else if (!g_refusedSince) g_refusedSince = now;
    else if (now - g_refusedSince >= g_giveUpMs) {
        g_heldOps.fetch_and(~held);
        g_refusedSince = 0;
        vhLog("saves: the game refused the held saves (bits %u) for %lu s: dropped", held, g_giveUpMs / 1000);
    }
}

void traceTick() {
    releaseHeldSaves();
    if (!g_countOnly || GetTickCount64() < g_countEnd) return;
    std::string r = traceStop();
    consolePrint(r);
    showNotification("Native count done: see ViceTrace.log");
}

// One save native's hook, enabled; its slot is published first, so no call meets the hook without the hold knowing it.
static void hookSave(uint64_t id, const char* name, std::atomic<Slot*>& out) {
    Slot* s = slotOf(id);
    out = s;
    MH_STATUS st = s ? MH_EnableHook(s->target) : MH_UNKNOWN;
    if (st == MH_OK || st == MH_ERROR_ENABLED) return;
    out = nullptr;
    vhLog("saves: %s could not be hooked (%d): those saves can't be held", name, st);
}

void saveGiveUpForTest(DWORD ms) { g_giveUpMs = ms; }

VH_API uint32_t holdGameSaves(DWORD ms) {
    if (!onScriptThread()) return 0xFFFFFFFFu;  // the first hold makes hooks, and the hook table is the tick's
    if (!g_saveHooksTried) {
        if (!ms) return 0;  // nothing to release: the hooks are made on the first hold
        g_saveHooksTried = true;
        g_holdUntil = GetTickCount64() + ms;  // before the hooks: a call the moment one goes on is held
        hookSave(kQueueSave, "_QUEUE_SAVEGAME_OPERATION", g_saveSlot);
        hookSave(kAutosave, "the free-roam autosave _0xC558FB942845F764", g_autoSlot);
        if (g_saveSlot.load() || g_autoSlot.load()) vhLog("saves: the game's save requests can be held now");
    }
    if (!g_saveSlot.load() && !g_autoSlot.load()) return 0xFFFFFFFFu;
    if (ms) g_refusedSince = 0;
    g_holdUntil = ms ? GetTickCount64() + ms : 0;
    return g_heldOps.load();
}

VH_API BOOL nativeWatch(uint64_t id, NativeWatcher watcher) {
    if (!onScriptThread()) return FALSE;  // hooks a native: the hook table is the tick's
    Slot* s = watcher ? slotOf(id) : nullptr;
    if (!s) return FALSE;
    for (auto& w : s->watch)
        if (w.load() == watcher) return TRUE;
    for (auto& w : s->watch) {
        if (w.load()) continue;
        MH_STATUS st = MH_EnableHook(s->target);
        if (st != MH_OK && st != MH_ERROR_ENABLED) return FALSE;
        w = watcher;
        s->watchers++;
        return TRUE;
    }
    return FALSE;  // four watch it already
}

// reloadPlugins: every plugin is about to be unloaded, and its watchers with it.
void watchersDrop() {
    Slot *keep = g_saveSlot.load(), *keepAuto = g_autoSlot.load();
    for (auto& [id, s] : g_slots) {
        if (!s->watchers.exchange(0)) continue;
        for (auto& w : s->watch) w = nullptr;
        if (!s->on && s != keep && s != keepAuto) MH_QueueDisableHook(s->target);
    }
    MH_ApplyQueued();
    while (g_inWatch.load()) Sleep(0);  // a watcher returns at once: this is not a wait on the game
}

VH_API void dropHeldSaves(uint32_t bits) {
    uint32_t was = g_heldOps.fetch_and(~bits) & bits;
    if (was) vhLog("saves: held saves dropped (bits %u)", was);
}

VH_API int autosaveRunning() {
    uint8_t* global = pattern(P_AUTOSAVE_JOB).at;
    if (!global) return -1;
    __try {
        uint8_t* job = *reinterpret_cast<uint8_t* volatile*>(global);
        return job && *reinterpret_cast<volatile int32_t*>(job + 8) == 1;  // the job's state: 1 queued or running
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
