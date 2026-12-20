// Story flow: the story is a graph of nodes run by game script (shared program 0x08D17348). Its runner applies node
// events on its tick: posting {node, kind 0, output port} completes an active node and fires that output, which is
// what a mission does when it ends. Above the runner sits the flow controller, which stops and starts the flow and
// runs the game's own flow jump (plan a path to target nodes and play it, over many frames). Layouts and offsets are
// for build 1.0.2.1 only; they come from decoding the script programs (story000_script.rpf) and the VM (notes in
// gta6-save-editor research/pso: findings/jumpcall.md and jumpruntime.md for the controller). Run in game on
// 2026-12-02 except "flow arm" ("flow jump" verified live on 2026-12-12 under VODKA 0.6.1, issue #20: jumping
// triggers real SARC0015 autosaves of the jumped chapter state, and jumping out of an active mission does not
// cleanly tear down the running mission script, so jump from free roam). "flow" reports before it acts.
//   flow                    status: program, runner, active node count
//   flow active [N]         the first N active node ids
//   flow finished [N]       the first N ids in the flow state's finished dictionary
//   flow node NODE          an active node's entry: its value object, the object's type, its first 8 qwords
//   flow post NODE PORT [KIND]   PostNodeEvent on the runner (refused unless NODE is active)
//   flow guid NODE          an active content node's content GUID and, for the chain to chapter 2, its name hash
//   flow pass NODE [CODE]   deliver content result CODE (default 0) to an active content node, as a mission end does
//                           (findings/resultcall.md), plus the Discovery bit and stats-bus messages of a pass
//   flow arm NODE... [code=N]   pass each node (as "flow pass") on the first frame it is active and waiting for its
//                           result while the runner ticks: before a mission that starts by itself can start
//   flow arm | flow arm clear   list / drop the armed nodes
//   flow ctl                the controller: busy byte, IsRunning, the flow API's current context
//   flow stop | flow start  StopFlow / StartFlow
//   flow jump NODE [NODE...] [flags=N] [restart=0|1] [timeout=FRAMES]   StopFlow, then the game's jump to those
//                           nodes (flags 30, restart 1, timeout 18000 by default); flowTick reports how it ended,
//                           with what the job waits on every 600 frames while it runs (findings/ticker.md, instance.md).
//                           Triggers real autosaves (back up saves first); jump from free roam, not mid-mission.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <cstdio>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

constexpr uint32_t kLib = 0x08D17348;                     // shared runtime program (file 973ba46b8bfc304b)
constexpr uint32_t kRunnerType = 15749, kStateType = 19552, kProviderType = 14843;  // its type indexes
constexpr uint32_t kPostNodeEvent = 0x6E49F6;             // runner method PostNodeEvent(NodeEvent), code offset
// The engine's script_call, the VM's newobj helper and the GC heap globals (pointers to the 16 MB old / 2 MB young
// spaces) are found by pattern (patterns.cpp): flow is off without them.
constexpr uint64_t kYoungSize = 0x200000;                 // the VM's newobj helper takes [young, young+0x1FFFFF] as young
constexpr uint64_t kHeaderMask = 0x00FFFFFFFFFFFFFFull;   // object header: type record, high byte = GC bits
// Type record (0x88 bytes, re-vm/NOTES.md): +0x10 identity hash, +0x1C index in its program, +0x34 generic
// definition, +0x50 its program (the VM's callvirt resolver reads it so at 0x53F351E), +0x6C i32, negative when the
// VM substitutes another record (jumpruntime.md (c)).
constexpr uint32_t kRecHash = 0x10, kRecIndex = 0x1C, kRecGeneric = 0x34, kRecProgram = 0x50, kRecFlags = 0x6C;
constexpr uint32_t kDictionary = 0x8000004A;              // generic definition token of Dictionary`2 (NOTES.md)
constexpr uint32_t kRunnerContext = 8;                    // runner VM +0: the FlowContext (runner.md 1)
// Runner object +0x20: 1 while the runner ticks, 0 while the game holds it (seen live 2026-12-02: 0 for as long as a
// mission was in progress, events posted then were not applied; StartFlow put it back to 1). Its writer is not decoded.
constexpr uint32_t kRunnerTicking = 0x20;
constexpr uint32_t kActive = 0x18, kFinished = 0x20;      // FlowContext VM +16 / +24 dictionaries (runner.md 1)
// Flow controller 08d17348:T17881 (jumpcall.md 1, fields from its ctor f_6f7ad4): +8 flow API (T3830), +16 runner,
// +32 state store (17ca1d94:T3869 for the story), +56 busy while a jump runs, +57 and +58 two flags (VM +49, +50).
constexpr uint32_t kCtlType = 17881, kApiType = 3830, kStoryProgram = 0x17CA1D94, kStoreType = 3869;
constexpr uint32_t kCtlApi = 8, kCtlRunner = 16, kCtlStore = 32, kCtlBusy = 56;
constexpr uint32_t kApiContext = 56;                      // T3830 VM +48: current FlowContext (set by f_bbd88)
// Controller methods, vtable v4 / v5 / v6 / v12 of T17881 (jumpcall.md 1); argc 1 {controller} except Jump.
constexpr uint32_t kStartFlow = 0x38B381, kStopFlow = 0x38B3B8, kIsRunning = 0x38B3ED;
constexpr uint32_t kJump = 0x7BC90E;                      // Jump(controller, ISet<int>, flags, token, restart) -> Task
constexpr uint64_t kNoToken = 0;                          // CancellationToken.None is the cell 0 (jumpruntime.md (a))
// The target set, built as the objective-jump step does it (17ca1d94 f_1e0b26, jumpcall.md 5): type T8699 of the
// collections program 0xB6CB0CEB (an import of 08d17348), allocated with the VM's newobj helper.
constexpr uint32_t kCollections = 0xB6CB0CEB, kSetType = 8699;
constexpr uint64_t kSetTypeHash = 0xCA428A12394DDACCull;  // T8699's identity hash in its program file
constexpr uint32_t kComparer = 0x3426C;                   // f_3426c: a new EqualityComparer<int>, argc 0
constexpr uint32_t kSetAdd = 0x1EFC10;                    // T8699.v13 Add(set, int) -> bool
// The VM heap is the game TLS block +0x1470 (newobj's allocator reads it so at 0x5369279); its +0x3978 counts the
// collections (incremented before every one, 0x3E1B20D / 0x3E1B347, the only way into the young collection).
constexpr uint32_t kTlsHeap = 0x1470, kHeapCollections = 0x3978;
constexpr uint8_t kThreadDone = 2;  // thread state when script_call's function returned: only then it copies results
constexpr DWORD kNoResult = 1;      // scriptCall: the function did not return, so no result cells
constexpr DWORD kVmSuspect = 2;     // scriptCall: refused, an earlier script_call faulted
// What a running jump waits on (ticker.md 1, instance.md 2; read only, for flowTick's progress lines). The applier
// 08d17348:T3813: VM +0 RequiresUpdate (the native host task calls its Update each frame while it is 1), VM +32 the
// job (Update f_628E2A). The content-instance service T7817: VM +0 dirty, +16 store (T11823, VM +28 = loaded),
// +24 queue of lookups (count at its VM +16), +56 lookups in flight, +60 disposed (pump f_666138).
constexpr uint32_t kApplierType = 3813, kApplierRequiresUpdate = 8, kApplierJob = 40;
constexpr uint32_t kServiceType = 7817, kContentStoreType = 11823;
constexpr uint32_t kServiceDirty = 8, kServiceStore = 24, kServiceQueue = 32, kQueueCount = 24, kServiceInFlight = 64,
                   kServiceDisposed = 68, kStoreReady = 36;
constexpr uint64_t kReportEvery = 600;  // frames between flowTick's lines while a jump is busy
// A node's behaviour (resultcall.md 2): runner -> binder 08d17348:T20563 {+8 runner, +16 executor T12027} ->
// executor +0x28 (VM +32) Dictionary<int node, T1558 {+0 descriptor T15850 (+8 node id), +8 behaviour, ...}>.
constexpr uint32_t kBinderType = 20563, kExecutorType = 12027, kDescType = 15850, kDeferredType = 22700;
constexpr uint32_t kBinderRunner = 8, kBinderExecutor = 16, kExecBehaviours = 0x28, kDescNode = 8;
// Dictionary`2 as the VM's FindEntry reads it (x86 0x524F840): the entry's key offset is the u8 at dictionary +0x29,
// its value offset the u16 at +0x2C.
constexpr uint32_t kDictKeyAt = 0x29, kDictValueAt = 0x2C;
// A content node's behaviour 17ca1d94:T4883 (resultcall.md 2, object offsets): +0x08 node id, +0x10 the pending
// Deferred T22700 (its +0x10 = the executor's delegate that posts the port), +0x50 completion listeners, +0x58 the
// content GUID (16 bytes), +0x70 the node's data object (its class = the node type), +0x78 stored result (0 = none),
// +0x7E 1 while it listens for its content's result.
constexpr uint32_t kBehaviourType = 4883;
constexpr uint64_t kBehaviourHash = 0xC9B96DA99E566EC4ull;
constexpr uint32_t kBehNode = 0x08, kBehDeferred = 0x10, kBehListeners = 0x50, kBehGuid = 0x58, kBehData = 0x70,
                   kBehResult = 0x78, kBehListening = 0x7E, kDeferredSink = 0x10;
// The content's own result handler 17ca1d94 f_14823C(behaviour, T10152 {i32 code, a, b} in 2 cells), no result: content
// off, result stored, tokens, port post (queued like "flow post"), completion listeners (resultcall.md 1). Its call
// tree also runs code of gamemodes.story000 0x0E8E47D1, whose statics only the story thread has (resultcall.md 5).
constexpr uint32_t kResultHandler = 0x14823C, kStoryModes = 0x0E8E47D1;
// Node data class (17ca1d94 type index) -> node type and the highest result code its port switch takes (f_1478E4,
// resultcall.md 3). A higher code stores a result but posts no port: the node would stay active for good.
struct ContentType { uint32_t type, node; uint64_t maxCode; };
constexpr ContentType kContentTypes[] = {
    {1316, 0x35D4C724, 0}, {2293, 0x5CCD7730, 1}, {537, 0x16A2BA4B, 2}, {1430, 0x3A48571F, 3}, {4424, 0xB5DACFE6, 4}};
constexpr uint32_t kCompletedType = 1316, kCompleted = 0x362E5B2F;  // T1316 posts "completed" for code 0
constexpr uint32_t kOptionPorts[] = {0xBC3BAA01, 0xCE764E76, 0x35749C75, 0x46DD3F46, 0xF9C1A50C};  // option1..5
// What a pass writes beside the handler, done as the game's jump does (17ca1d94 f_124BBA, resultcall.md 4), C = the
// content name hash: Discovery F704(C, 7), stats bus B348(C), and one frame later D247(C, 1, 0).
constexpr uint64_t kDiscovery = 0xF7049FB4CE6EA969ull, kStatsPass = 0xB3482A05B38622A2ull,
                   kStatsResult = 0xD247C0815238CA93ull;

// Content name hash (= joaat of the mission id) of the story-chain nodes, from the content database
// (resultcall_check.py). shortcut: only the Lab Fees -> mtl_wake chain; read the content DB at run time (T13046.s0,
// not worked out) when other nodes need the Discovery / stats extras.
uint32_t contentName(uint32_t node) {
    static const uint32_t t[][2] = {
        {0xBE16EF50, 0x5AE70594}, {0x3A0F4AB6, 0xC8513199}, {0x8D1D5CB9, 0x21D03E4F}, {0x2BDCBCCF, 0x2F494854},
        {0xCF59487D, 0x617A1865}, {0x82F71C77, 0xE5A812FE}, {0x76020812, 0x7E930962}, {0x286E9662, 0x07560ABE},
        {0x018E507B, 0x3AA96629}, {0xEA7EAE22, 0xFE5BFE97}, {0xCD5BE500, 0xA4F1724D}, {0x9958F01A, 0x69342474},
        {0x8A13EAEB, 0x30F17E42}, {0xC0247E09, 0x10BE4C94}, {0x25012A4D, 0x420623AF}, {0xC86B8CD3, 0xBBBBEBF6},
        {0x57992DCC, 0xC943252B}, {0x9FD70CAD, 0x1A05C1AB}, {0x553AED00, 0xF59BC26A},
        {0xA03CE927, 0x3C9B93B4}};  // the last one: mtl_wake, the first chapter 2 mission (ch2entry.md)
    for (auto& e : t)
        if (e[0] == node) return e[1];
    return 0;
}

bool readable(uint64_t p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (p < 0x10000 || p + n < p) return false;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}

bool rd(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    __try {
        memcpy(out, reinterpret_cast<void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool wr(uint64_t p, const void* v, size_t n) {
    if (!readable(p, n)) return false;
    __try {
        memcpy(reinterpret_cast<void*>(p), v, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t q64(uint64_t p) { uint64_t v = 0; rd(p, &v, 8); return v; }
uint32_t q32(uint64_t p) { uint32_t v = 0; rd(p, &v, 4); return v; }
uint8_t q8(uint64_t p) { uint8_t v = 0; rd(p, &v, 1); return v; }

// The current script thread, as the VM keeps it: game TLS block + 0x1478 (the block from spawn.cpp's slot search).
uint64_t scriptThread(uint64_t* tls = nullptr) {
    uint64_t block = reinterpret_cast<uint64_t>(vhGameBlock()), th = block ? q64(block + 0x1478) : 0;
    if (!th || !readable(th + 0x20, 8)) return 0;
    if (tls) *tls = block;
    return th;
}

uint64_t wrapperOf(uint32_t id);                       // below, with the script access exports
uint64_t importEntry(uint64_t prog, uint32_t module);  // below

// The shared program, from the thread's root program's imports (24-byte entries: +0 program, +8 name hash).
uint64_t libProgram(uint64_t thread, bool strict) {
    uint64_t root = q64(thread + 0x20), tab = q64(root + 0x148);
    uint32_t n = q32(root + 0x144);
    for (uint32_t i = 0; tab && i < n && i < 512; i++)
        if (q32(tab + i * 24ull + 8) == kLib) return q64(tab + i * 24ull);
    if (strict) return 0;
    // The current thread doesn't import it: another running script's root program may (scriptList, wrapperOf)
    uint32_t ids[64];
    const int running = scriptList(ids, nullptr, 64);
    for (int i = 0; i < running && i < 64; i++)
        if (const uint64_t w = wrapperOf(ids[i]), e = w ? importEntry(q64(w + 0x270), kLib) : 0; e) return q64(e);
    return 0;
}

// Program NAME from PROG's imports, if the program found there carries that name hash itself.
uint64_t importOf(uint64_t prog, uint32_t name) {
    uint64_t tab = q64(prog + 0x148);
    for (uint32_t i = 0, n = q32(prog + 0x144); tab && i < n && i < 512; i++)
        if (q32(tab + i * 24ull + 8) == name) {
            uint64_t p = q64(tab + i * 24ull);
            return q32(p + 0x10) == name ? p : 0;
        }
    return 0;
}

uint64_t typeRecord(uint64_t prog, uint32_t t) {
    uint64_t types = q64(prog + 0x30);
    return types ? types + 0x88ull * t : 0;
}

bool is(uint64_t obj, uint64_t rec) { return obj && (q64(obj) & kHeaderMask) == rec; }

// "PROGRAM:T<index>" of an object's type when its record is where its own program says, else "".
std::string typeOf(uint64_t obj) {
    uint64_t rec = q64(obj) & kHeaderMask, prog = q64(rec + kRecProgram);
    uint32_t idx = q32(rec + kRecIndex);
    if (!rec || typeRecord(prog, idx) != rec) return "";
    char b[32];
    snprintf(b, sizeof(b), "%08X:T%u", q32(prog + 0x10), idx);
    return b;
}

// A Dictionary`2 by its type: a resolvable record whose generic definition is Dictionary`2.
bool dictionary(uint64_t d) { return !typeOf(d).empty() && q32((q64(d) & kHeaderMask) + kRecGeneric) == kDictionary; }

// Long-lived objects the heap scan collects by header, each checked where it is used.
constexpr uint32_t kScanned[] = {kCtlType, kBinderType, kServiceType, kApplierType};
enum { kCtls, kBinders, kServices, kAppliers, kScanCount };

struct Flow {
    uint64_t thread = 0, tls = 0, prog = 0, runner = 0, state = 0;  // tls: the game TLS block of thread
    uint64_t rec[3] = {};                               // runner, state, provider
    std::vector<std::pair<uint64_t, uint64_t>> found;  // every {runner, state}: more than one flow can run at once
    std::vector<uint64_t> objs[kScanCount];            // objects with the header of kScanned[i], not yet checked
    std::string why;
};

// fn(address, header) for every 8-byte word of each GC heap's committed read-write regions (the spaces grow in
// chunks), at most 1 GB in all.
template <typename F>
void scanHeaps(F&& fn) {
    static std::vector<uint64_t> buf;
    uint64_t budget = 1ull << 30;
    for (EnginePattern g : {P_OLD_SPACE, P_YOUNG_SPACE}) {
        uint64_t p = q64(reinterpret_cast<uint64_t>(pattern(g).at));  // 0 when not found: the space is skipped
        MEMORY_BASIC_INFORMATION mi;
        if (!p || !VirtualQuery(reinterpret_cast<void*>(p), &mi, sizeof(mi))) continue;
        void* alloc = mi.AllocationBase;
        for (uint64_t q = reinterpret_cast<uint64_t>(alloc);
             VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) && mi.AllocationBase == alloc && budget;
             q += mi.RegionSize) {
            if (mi.State != MEM_COMMIT || !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))) continue;
            uint64_t lo = q, n = std::min<uint64_t>(mi.RegionSize, budget);
            budget -= n;
            buf.resize(n / 8);
            if (!rd(lo, buf.data(), n)) continue;
            for (size_t i = 0; i < buf.size(); i++) fn(lo + i * 8, buf[i] & kHeaderMask);
        }
    }
}

// Scans the heaps for an object of the runner type whose state and provider check out.
Flow findFlow() {
    Flow f;
    if (!storyLayoutKnown()) return f.why = "flow does not know this game build's programs", f;  // their layout
    if (std::string off = patternNeed({P_SCRIPT_CALL, P_OLD_SPACE, P_YOUNG_SPACE}); !off.empty())
        return f.why = "flow is " + off, f;
    f.thread = scriptThread(&f.tls);
    if (!f.thread) return f.why = "no script thread here", f;
    f.prog = libProgram(f.thread, false);
    if (!f.prog) {
        char b[160];
        snprintf(b, sizeof(b), "program 0x08D17348 not found from script thread 0x%llX (root program 0x%llX, name 0x%08X)",
                 static_cast<unsigned long long>(f.thread), static_cast<unsigned long long>(q64(f.thread + 0x20)),
                 q32(q64(f.thread + 0x20) + 0x10));
        return f.why = b, f;
    }
    f.rec[0] = typeRecord(f.prog, kRunnerType), f.rec[1] = typeRecord(f.prog, kStateType);
    f.rec[2] = typeRecord(f.prog, kProviderType);
    uint64_t scan[kScanCount];
    for (int k = 0; k < kScanCount; k++) scan[k] = typeRecord(f.prog, kScanned[k]);
    scanHeaps([&](uint64_t obj, uint64_t h) {
        for (int k = 0; k < kScanCount; k++)
            if (scan[k] && h == scan[k] && std::find(f.objs[k].begin(), f.objs[k].end(), obj) == f.objs[k].end())
                f.objs[k].push_back(obj);
        if (h != f.rec[0]) return;
        uint64_t st = q64(obj + 8);
        if (is(st, f.rec[1]) && is(q64(st + 0x10), f.rec[2]) &&
            std::find_if(f.found.begin(), f.found.end(), [&](auto& x) { return x.first == obj; }) == f.found.end())
            f.found.push_back({obj, st});
    });
    if (f.found.empty()) return f.why = "no runner object in the script heaps", f;
    return f;
}

// A dictionary of the flow state, {+0x10 entries array, +0x18 count, +0x24 free count}; the array keeps its element
// size at +0x10 and data from +0x28; an entry is {i32 hash, i32 next, i32 key, ...}, with the ActiveNode* at +16 in
// the active nodes' dictionary.
struct Active { uint32_t node; uint64_t value; };
std::vector<Active> entries(uint64_t dict) {
    std::vector<Active> out;
    uint64_t arr = q64(dict + 0x10);
    int32_t count = static_cast<int32_t>(q32(dict + 0x18));
    uint32_t esz = q32(arr + 0x10);
    if (!dict || !arr || count <= 0 || count > 100000 || esz < 16 || esz > 64) return out;
    for (int32_t i = 0; i < count; i++) {
        uint64_t e = arr + 0x28 + static_cast<uint64_t>(i) * esz;
        if (static_cast<int32_t>(q32(e)) < 0) continue;  // a free slot
        out.push_back({q32(e + 8), esz >= 24 ? q64(e + 16) : 0});
    }
    return out;
}
std::vector<Active> activeNodes(const Flow& f) { return entries(q64(f.state + kActive)); }

struct FnRef { uint32_t offset, pad; uint64_t program; };
using ScriptCallFn = void (*)(void*, FnRef*, uint32_t, const uint64_t*, uint64_t*, uint32_t);
using NewObjFn = void (*)(uint64_t* out, uint64_t rec);

// script_call runs the VM only while the thread's state byte (+0x10) is 1. This runs inside a game script's own
// native call, so the byte is put back afterwards for the script that is mid-run. script_call copies retc result
// cells to ret only when the function returned (state 2 after the run, 0x3DE206B); the run loop writes state 2 on
// every normal return whatever retc is (0x3DE7D62), so this says kNoResult when it did not.
// A fault inside script_call leaves the VM thread's frame, stack top, call depth (+0x48 / +0x50 / +0x60 / +0x90) and
// TLS+0x1478 as they were mid-call (restored only on its normal return, 0x3DE1FE2..0x3DE205B); that can't be undone
// from here, so only the state byte is put back and every later call is refused (g_vmSuspect). A function that did
// not return (a native changed the state, 0x3DE6E6D) leaves its frame pushed the same way.
bool g_vmSuspect = false;
DWORD g_lastFunctionCall = 0;  // scriptFunctionCall's scriptCall result, for the flow's messages
DWORD scriptCall(uint64_t thread, FnRef* fn, uint32_t argc, const uint64_t* args, uint64_t* ret = nullptr,
                 uint32_t retc = 0) {
    if (g_vmSuspect) return kVmSuspect;
    uint64_t own[4] = {};
    volatile bool saved = false;  // volatile: read in __except after a fault
    volatile uint8_t was = 0;
    __try {
        auto state = reinterpret_cast<uint8_t*>(thread + 0x10);
        was = *state;
        saved = true;
        *state = 1;
        reinterpret_cast<ScriptCallFn>(pattern(P_SCRIPT_CALL).at)(reinterpret_cast<void*>(thread), fn, argc, args,
                                                                  ret ? ret : own, ret ? retc : 0);
        uint8_t done = *state;
        *state = was;
        if (done == kThreadDone) return 0;
        g_vmSuspect = true;
        vhLog("flow: script_call did not return (state %u): the script thread is suspect, every later flow call is "
              "refused", done);
        return kNoResult;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DWORD x = GetExceptionCode();
        if (saved) {
            uint8_t w = was;
            wr(thread + 0x10, &w, 1);
            g_vmSuspect = true;
            vhLog("flow: script_call faulted 0x%08X: the script thread is suspect, every later flow call is refused", x);
        }
        return x;
    }
}

// A new object of the type REC, made the way the VM's newobj does; 0 if the helper faulted, which may leave the heap
// half-updated, so every later VM call is refused then.
uint64_t newObj(uint64_t rec) {
    uint64_t out = 0;
    __try {
        reinterpret_cast<NewObjFn>(pattern(P_NEWOBJ).at)(&out, rec);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_vmSuspect = true;
        vhLog("flow: newobj faulted 0x%08X: the script thread is suspect, every later flow call is refused",
              GetExceptionCode());
        return 0;
    }
    return out;
}

DWORD runHandler(void* h, NativeContext* c) {
    __try {
        reinterpret_cast<Handler>(h)(c);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

std::string hex(uint64_t v) {
    char b[24];
    snprintf(b, sizeof(b), "0x%llX", static_cast<unsigned long long>(v));
    return b;
}

// base 16 for node ids: the listings print them without 0x, and base 0 would read such a token as octal or decimal.
bool num(const std::string& s, uint64_t& out, int base = 0) {
    char* end = nullptr;
    out = strtoull(s.c_str(), &end, base);
    return end && !*end && !s.empty();
}

// A native by id through its bound handler, under SEH: flowTick runs outside the plugin fibers, where vh::invoke
// refuses. "" when it returned, else why not.
std::string native(uint64_t id, std::vector<uint64_t> args) {
    void* h = nativeHandler(id);
    if (!h) return "native " + hex(id) + " is not in this build";
    uint64_t ret[4] = {};
    NativeContext c{args.data(), ret, static_cast<int32_t>(args.size()), 4};
    vhLog("flow: native %016llX, %zu args", static_cast<unsigned long long>(id), args.size());
    DWORD x = runHandler(h, &c);
    return x ? "native " + hex(id) + " faulted " + hex(x) : "";
}

// Calls the script function at OFF in PROG, with retc result cells in *ret if given (retc 0: only whether it
// returned); "" when it ran and returned, else why not.
std::string call(uint64_t thread, uint64_t prog, uint32_t off, std::vector<uint64_t> args, uint64_t* ret = nullptr,
                 uint32_t retc = 1) {
    vhLog("flow: calling 0x%X in %08X, %zu args", off, q32(prog + 0x10), args.size());
    DWORD x = 0;
    if (thread == scriptThread()) {  // the flow's calls go through the export (B19); its result code for the messages
        scriptFunctionCall(q32(prog + 0x10), off, args.data(), static_cast<int>(args.size()), ret, ret ? static_cast<int>(retc) : 0);
        x = g_lastFunctionCall;
    } else {
        FnRef fn{off, 0, prog};
        x = scriptCall(thread, &fn, static_cast<uint32_t>(args.size()), args.data(), ret, ret ? retc : 0);
    }
    vhLog("flow: 0x%X -> %s, result 0x%llX", off, x ? "failed" : "ok", static_cast<unsigned long long>(ret ? *ret : 0));
    if (!x) return "";
    if (x == kVmSuspect) return "refused: an earlier script call faulted, the script thread is suspect (reload the game)";
    return "script function " + hex(off) +
           (x == kNoResult ? " did not return: the script thread is suspect (reload the game)" : " faulted " + hex(x));
}

// IsRunning: "true", "false", or why it couldn't be read.
std::string running(uint64_t thread, uint64_t prog, uint64_t ctl) {
    uint64_t r = 0;
    std::string e = call(thread, prog, kIsRunning, {ctl}, &r);
    return !e.empty() ? e : static_cast<uint8_t>(r) ? "true" : "false";
}

// The controller passes: its own type, the given runner at +16, the API type at +8, the story's state store at +32.
// The store's program comes from its type record; it is checked by its name hash and by where the record sits.
bool ctlOk(uint64_t prog, uint64_t ctl, uint64_t runner) {
    uint64_t srec = q64(q64(ctl + kCtlStore)) & kHeaderMask, story = q64(srec + kRecProgram);
    return q32(prog + 0x10) == kLib && is(ctl, typeRecord(prog, kCtlType)) && q64(ctl + kCtlRunner) == runner &&
           is(runner, typeRecord(prog, kRunnerType)) && is(q64(ctl + kCtlApi), typeRecord(prog, kApiType)) &&
           srec && q32(story + 0x10) == kStoryProgram && srec == typeRecord(story, kStoreType);
}

// A jump in progress, watched by flowTick. The controller and runner are long-lived objects found by the heap scan,
// re-checked by their headers on every frame; no pointer to the target set or the returned task is kept.
struct PendingJump {
    bool on;
    uint64_t prog, ctl, runner, ctxBefore;
    size_t activeBefore;
    uint64_t timeout, polls, applier, service, restart;
} g_jump;

using Lines = std::vector<std::pair<std::string, bool>>;

// The applier's and the content-instance service's state, each re-checked by its header first. No manual tick and
// no fade (ticker.md 3, instance.md 5): the game's native host task calls the applier's Update every frame, and
// without a fade each content lookup waits for the next update of the service instead of completing at once.
// Open: who updates that service each frame is not pinned, and the fade-out / fade-in natives are not identified;
// these lines show which of the two a stalled jump waits on.
std::string jobState(uint64_t prog, uint64_t applier, uint64_t service) {
    std::string s = is(applier, typeRecord(prog, kApplierType))
                        ? "applier RequiresUpdate " + std::to_string(q8(applier + kApplierRequiresUpdate)) + " job " +
                              hex(q64(applier + kApplierJob))
                        : "applier not found";
    if (!is(service, typeRecord(prog, kServiceType))) return s + "; content service not found";
    uint64_t store = q64(service + kServiceStore);
    return s + "; content service dirty " + std::to_string(q8(service + kServiceDirty)) + " queued " +
           std::to_string(static_cast<int32_t>(q32(q64(service + kServiceQueue) + kQueueCount))) + " in flight " +
           std::to_string(static_cast<int32_t>(q32(service + kServiceInFlight))) + " disposed " +
           std::to_string(q8(service + kServiceDisposed)) + " store loaded " +
           (is(store, typeRecord(prog, kContentStoreType)) ? std::to_string(q8(store + kStoreReady)) : "?");
}

// The thread's root program imports the story programs (17ca1d94 and gamemodes.story000): only the story thread has
// their statics, which the jump's and the result handler's call trees use (resultcall.md 5, ticker.md 3).
std::string storyThread(const Flow& f) {
    uint64_t root = q64(f.thread + 0x20);
    if (importOf(root, kStoryProgram) && importOf(root, kStoryModes)) return "";
    char b[160];
    snprintf(b, sizeof(b), "the current script thread (root program %08X) doesn't import 17CA1D94 and 0E8E47D1: not "
             "the story thread, refused", q32(root + 0x10));
    return b;
}

// StopFlow, the target set, Jump: all inside this one call, so the raw pointers to the new set and comparer never
// outlive this frame. Anything failing after StopFlow calls StartFlow again.
void startJump(const Flow& f, uint64_t ctl, const std::vector<uint64_t>& ids, uint64_t flags, uint64_t restart,
               uint64_t timeout, Lines& out) {
    auto say = [&](const std::string& s, bool ok) {
        out.push_back({s, ok});
        vhLog("flow jump: %s", s.c_str());
    };
    if (std::string off = patternNeed({P_NEWOBJ}); !off.empty()) return say("jump is " + off, false);
    // The set's program, as 08d17348 imports it; the thread's root program must import the same one.
    uint64_t coll = importOf(f.prog, kCollections), rec = typeRecord(coll, kSetType);
    if (!coll || importOf(q64(f.thread + 0x20), kCollections) != coll || q64(rec + kRecHash) != kSetTypeHash)
        return say("program 0xB6CB0CEB or its set type T8699 is not where expected: refused", false);
    if (static_cast<int32_t>(q32(rec + kRecFlags)) < 0)
        return say("the VM substitutes another type for the set type (record +0x6C < 0): refused", false);
    if (q8(ctl + kCtlBusy)) return say("the controller is busy (a jump is running): refused", false);
    if (std::string e = storyThread(f); !e.empty()) return say(e, false);
    // The comparer, then the set, are held only here, where the GC can't see them: a collection would free or move
    // them, so every step that can allocate is followed by a look at the heap's collection count.
    uint64_t collections = q64(f.tls + kTlsHeap) + kHeapCollections;
    if (!readable(collections, 8)) return say("the VM heap's collection count is not readable: refused", false);
    uint64_t applier = f.objs[kAppliers].empty() ? 0 : f.objs[kAppliers][0];
    uint64_t service = f.objs[kServices].size() == 1 ? f.objs[kServices][0] : 0;
    uint64_t store = q64(service + kServiceStore);
    // A store that isn't loaded holds every content lookup queued: the job would stall, controller busy, flow stopped
    // (instance.md 4).
    if (is(service, typeRecord(f.prog, kServiceType)) && is(store, typeRecord(f.prog, kContentStoreType)) &&
        !q8(store + kStoreReady))
        return say("the content store is not loaded: the jump would stall at its first content item; refused", false);
    // shortcut: the first applier / the only service found by the heap scan, not the ones the controller reaches (a
    // stale one is possible; read only), upgrade once that path is decoded.
    say("before: " + jobState(f.prog, applier, service) + " (" + std::to_string(f.objs[kAppliers].size()) +
            " appliers, " + std::to_string(f.objs[kServices].size()) + " content services found; shown: applier " +
            hex(applier) + ", service " + hex(service) + ")",
        true);
    uint64_t ctxBefore = q64(f.runner + kRunnerContext);
    size_t before = activeNodes(f).size();
    auto fail = [&](const std::string& why) {
        std::string e = call(f.thread, f.prog, kStartFlow, {ctl});
        say(why + "; StartFlow " + (e.empty() ? "called, IsRunning " + running(f.thread, f.prog, ctl) : "failed: " + e),
            false);
    };
    say("StopFlow", true);
    std::string e = call(f.thread, f.prog, kStopFlow, {ctl}), r;
    if (!e.empty()) return fail("StopFlow: " + e);
    if ((r = running(f.thread, f.prog, ctl)) != "false") return fail("IsRunning is " + r + " after StopFlow");
    uint64_t cmp = 0;
    if (!(e = call(f.thread, coll, kComparer, {}, &cmp)).empty()) return fail("comparer: " + e);
    const uint64_t gc0 = q64(collections);
    const std::string gcRan = "a garbage collection ran while the set was built (the comparer or set may have moved)";
    if (typeOf(cmp).empty()) return fail("the comparer " + hex(cmp) + " has no valid type");
    uint64_t cmpHeader = q64(cmp) & kHeaderMask, young = q64(reinterpret_cast<uint64_t>(pattern(P_YOUNG_SPACE).at));
    vhLog("flow jump: comparer %s %s, allocating the set", hex(cmp).c_str(), typeOf(cmp).c_str());
    uint64_t set = newObj(rec);
    // A fresh object is young; an old one would need the card mark the VM's own reference stores make.
    if (!is(set, rec) || set < young || set - young >= kYoungSize) return fail("allocating the set gave " + hex(set));
    if (q64(collections) != gc0) return fail(gcRan);
    // The fields as f_1e0b26 0x1E0BD6..0x1E0BFE sets them: VM +16 comparer, +4 = 0, +0 = 0, +8 = -1, +12 = 0.
    int32_t zero = 0, minus1 = -1;
    if (!wr(set + 24, &cmp, 8) || !wr(set + 12, &zero, 4) || !wr(set + 8, &zero, 4) || !wr(set + 16, &minus1, 4) ||
        !wr(set + 20, &zero, 4))
        return fail("writing the set's fields failed");
    for (uint64_t id : ids) {
        uint64_t added = 0;
        if (!(e = call(f.thread, coll, kSetAdd, {set, id}, &added)).empty()) return fail("Add " + hex(id) + ": " + e);
        if (q64(collections) != gc0) return fail(gcRan);  // the set moved under Add: the next Add must not run on it
    }
    // shortcut: a collection started on another OS thread after the last count and before Jump copies its arguments
    // would go unseen (not known whether the VM collects while a script is in a native); upgrade to a VM-visible slot
    // if a live jump ever fails oddly after "Jump: set".
    if (!is(set, rec) || q64(set + 24) != cmp || (q64(cmp) & kHeaderMask) != cmpHeader)
        return fail("the set or its comparer changed while it was built (a GC?)");
    say("Jump: set " + hex(set) + " with " + std::to_string(ids.size()) + " ids, flags " + std::to_string(flags) +
            ", restart " + std::to_string(restart) + " (triggers real autosaves; jump from free roam)",
        true);
    uint64_t task = 0;
    if (!(e = call(f.thread, f.prog, kJump, {ctl, set, flags, kNoToken, restart}, &task)).empty())
        return fail("Jump: " + e);
    g_jump = {true, f.prog, ctl, f.runner, ctxBefore, before, timeout, 0, applier, service, restart};
    say("Jump returned task " + hex(task) + ", busy " + std::to_string(q8(ctl + kCtlBusy)) +
            ": the outcome is reported when busy clears (watching up to " + std::to_string(timeout) + " frames)",
        true);
}

// An active content node's behaviour and node type; beh 0 or type null with why when it isn't one.
struct Content {
    uint64_t beh = 0, story = 0;
    const ContentType* type = nullptr;
    std::string why;
};
Content contentOf(const Flow& f, uint32_t node) {
    Content c;
    uint64_t exec = 0;
    int binders = 0;
    for (uint64_t b : f.objs[kBinders])
        if (q64(b + kBinderRunner) == f.runner && is(q64(b + kBinderExecutor), typeRecord(f.prog, kExecutorType)))
            exec = q64(b + kBinderExecutor), binders++;
    if (binders != 1)
        return c.why = std::to_string(binders) + " binders (08D17348:T20563) of this runner check out, need 1", c;
    uint64_t d = q64(exec + kExecBehaviours), arr = q64(d + 0x10);
    int32_t count = static_cast<int32_t>(q32(d + 0x18));
    uint32_t esz = q32(arr + 0x10), ko = q8(d + kDictKeyAt), vo = q32(d + kDictValueAt) & 0xFFFF;
    if (!dictionary(d) || !arr || count <= 0 || count > 100000 || esz > 128 || ko < 8 || vo < ko + 4 || vo + 16 > esz)
        return c.why = "the executor's node dictionary " + hex(d) + " does not look as expected (count " +
                       std::to_string(count) + ", entry size " + std::to_string(esz) + ", key at +" +
                       std::to_string(ko) + ", value at +" + std::to_string(vo) + ")",
               c;
    for (int32_t i = 0; i < count && !c.beh; i++) {
        uint64_t e = arr + 0x28 + static_cast<uint64_t>(i) * esz, desc = q64(e + vo);
        if (static_cast<int32_t>(q32(e)) < 0 || q32(e + ko) != node) continue;  // a free slot, another node
        if (!is(desc, typeRecord(f.prog, kDescType)) || q32(desc + kDescNode) != node)
            return c.why = "the executor's entry for this node has no matching descriptor", c;
        c.beh = q64(e + vo + 8);
    }
    if (!c.beh) return c.why = "the executor has no behaviour for this node", c;
    uint64_t rec = q64(c.beh) & kHeaderMask;
    c.story = q64(rec + kRecProgram);
    if (q32(c.story + 0x10) != kStoryProgram || typeRecord(c.story, kBehaviourType) != rec ||
        q64(rec + kRecHash) != kBehaviourHash)
        return c.why = "not a content node: its behaviour " + hex(c.beh) + " is " + typeOf(c.beh), c.beh = 0, c;
    for (auto& t : kContentTypes)
        if (is(q64(c.beh + kBehData), typeRecord(c.story, t.type))) c.type = &t;
    if (!c.type)
        c.why = "a content node of a type that takes no result (data " + typeOf(q64(c.beh + kBehData)) + ")";
    return c;
}

// "content GUID <32 hex digits, memory = file order> name <hash> type <node type> ..." of a content behaviour.
std::string describe(const Content& c, uint32_t node) {
    uint8_t g[16] = {};
    rd(c.beh + kBehGuid, g, sizeof(g));
    std::string s = "node " + hex(node) + "  content GUID ";
    for (uint8_t x : g) {
        char b[4];
        snprintf(b, sizeof(b), "%02X", x);
        s += b;
    }
    uint32_t name = contentName(node);
    s += name ? "  name " + hex(name) : "  name unknown (only the chain to chapter 2 is known)";
    if (c.type) s += "  type " + hex(c.type->node) + " (codes 0.." + std::to_string(c.type->maxCode) + ")";
    return s + "  behaviour " + hex(c.beh) + "  result " + std::to_string(q32(c.beh + kBehResult)) + "  listening " +
           std::to_string(q8(c.beh + kBehListening)) + "  deferred " + hex(q64(c.beh + kBehDeferred));
}

// Content name hashes owed the stats-bus result D247 one frame after B348; true once a tick has passed.
std::vector<std::pair<uint32_t, bool>> g_stats;

// "flow pass": the content's own result handler on the node's behaviour, then the Discovery / stats extras. Every
// check comes first; nothing is changed when one fails.
// A pass on a running mission would switch its content off under its script; a mission in progress holds the
// runner (+0x20 = 0), and every caller refuses then.
void passResult(const Flow& f, uint32_t node, uint64_t code, Lines& out) {
    auto say = [&](const std::string& s, bool ok) {
        out.push_back({s, ok});
        vhLog("flow pass: %s", s.c_str());
    };
    Content c = contentOf(f, node);
    if (!c.beh) return say(c.why + ": refused, nothing done", false);
    say(describe(c, node), true);
    if (!c.type) return say(c.why + ": refused, nothing done", false);
    if (code > c.type->maxCode)
        return say("code " + std::to_string(code) + " is not valid for a " + hex(c.type->node) +
                       " node: it would store a result and post no port; refused, nothing done", false);
    uint64_t def = q64(c.beh + kBehDeferred);
    if (q32(c.beh + kBehNode) != node || q32(c.beh + kBehResult) || q8(c.beh + kBehListening) != 1 ||
        !(q64(c.beh + kBehGuid) | q64(c.beh + kBehGuid + 8)))
        return say("the behaviour is not waiting for a result (node, result, listening or GUID): refused, nothing done",
                   false);
    if (!is(def, typeRecord(f.prog, kDeferredType)) || !q64(def + kDeferredSink))
        return say("no pending Deferred with a subscriber: the port would not be posted; refused, nothing done", false);
    if (std::string e = storyThread(f); !e.empty()) return say(e + ", nothing done", false);
    if (importOf(q64(f.thread + 0x20), kStoryProgram) != c.story)
        return say("the behaviour's program is not the 17CA1D94 this thread imports: refused, nothing done", false);
    uint32_t port = c.type->type == kCompletedType ? kCompleted : kOptionPorts[code];
    bool listeners = q64(c.beh + kBehListeners) != 0;
    say("calling the result handler 0x14823C with code " + std::to_string(code) + " (port " + hex(port) + ")", true);
    // T10152 {code, a 0, b 1}, the mission framework's default event (resultcall.md 1); only code is read. Nothing
    // read before the call is used after it: the VM allocates inside it.
    uint64_t returned = 0;
    std::string e = call(f.thread, c.story, kResultHandler, {c.beh, code, 1}, &returned, 0);
    if (!e.empty())
        return say(e + ": how far it got is unknown; check with flow guid / flow active (no extras sent)", false);
    say("the handler returned. By its code it switched the content off (if it was on), stored result " +
            std::to_string(code + 1) + ", added the result tokens and queued port " + hex(port) +
            " (applied on the runner's next tick: check with flow active); completion listeners: " +
            (listeners ? "called (ScriptGameCompletion is written only if the content record is found; check the next "
                         "save)"
                       : "none on this behaviour"),
        true);
    uint32_t name = contentName(node);
    if (!name) return say("not sent: Discovery bit and stats-bus messages (the content name hash is unknown)", false);
    std::string d = native(kDiscovery, {name, 7}), s = native(kStatsPass, {name});
    if (s.empty()) g_stats.push_back({name, false});
    say("Discovery F704(" + hex(name) + ", 7) " + (d.empty() ? "sent" : d) + "; stats bus B348 " +
            (s.empty() ? "sent, D247(" + hex(name) + ", 1, 0) follows next frame" : s + ", so no D247"),
        d.empty() && s.empty());
}

// "flow arm": nodes to pass the moment they can be, checked on every frame by flowTick. The flow found when arming
// is kept (runner, state, the scanned binders and controllers) and re-checked by its headers each frame, so no heap
// scan runs per frame; the thread is the current one. Not kept across a load: arm again after loading a save.
struct Armed { uint32_t node; uint64_t code; };
std::vector<Armed> g_armed;
Flow g_armFlow;

// The kept flow, still valid for this frame (thread = the current one), or why not.
std::string armFlowNow() {
    Flow& f = g_armFlow;
    if (q32(f.prog + 0x10) != kLib || !is(f.runner, f.rec[0])) return "the runner moved or is gone";
    f.state = q64(f.runner + 8);
    if (!is(f.state, f.rec[1])) return "the runner's state no longer checks out";
    f.thread = scriptThread(&f.tls);
    return "";
}

// One frame of "flow arm": passes each armed node that is active, listening, with a subscribed Deferred, while the
// runner ticks, no jump is watched and the controller is idle; waits otherwise. Runs on the story thread only.
void armTick() {
    if (g_armed.empty()) return;
    auto say = [](const std::string& s) {
        consolePrint("flow arm: " + s);
        vhLog("flow arm: %s", s.c_str());
    };
    if (g_vmSuspect) return g_armed.clear(), say("an earlier script call faulted: every armed node dropped");
    if (std::string e = armFlowNow(); !e.empty()) return g_armed.clear(), say(e + ": every armed node dropped");
    Flow& f = g_armFlow;
    if (g_jump.on || !f.thread || !libProgram(f.thread, true) || !storyThread(f).empty() ||
        !q8(f.runner + kRunnerTicking))
        return;  // not now: try again next frame
    for (uint64_t c : f.objs[kCtls])
        if (ctlOk(f.prog, c, f.runner) && q8(c + kCtlBusy)) return;
    std::vector<Active> act = activeNodes(f);
    for (auto it = g_armed.begin(); it != g_armed.end();) {
        uint32_t node = it->node;
        if (std::none_of(act.begin(), act.end(), [&](const Active& x) { return x.node == node; })) {
            ++it;
            continue;
        }
        Content c = contentOf(f, node);
        if (!c.beh || !c.type || it->code > c.type->maxCode) {  // active, but this pass can never be given
            say("node " + hex(node) + ": " + (c.type ? "code " + std::to_string(it->code) + " is not valid for it" : c.why) +
                    ": disarmed");
            it = g_armed.erase(it);
            continue;
        }
        uint64_t def = q64(c.beh + kBehDeferred);
        if (q32(c.beh + kBehResult) || q8(c.beh + kBehListening) != 1 ||
            !is(def, typeRecord(f.prog, kDeferredType)) || !q64(def + kDeferredSink)) {
            ++it;  // active, but not waiting for its result yet
            continue;
        }
        Lines out;
        passResult(f, node, it->code, out);
        for (auto& l : out) consolePrint("flow arm: " + l.first);
        it = g_armed.erase(it);
        if (g_vmSuspect) return;
    }
}

// For the SDK's state exports: the runner the console uses (the one with the most active nodes) and, when CTL is
// asked for, its controller on a thread that may call it. "" or why not.
std::string storyFlow(Flow& f, uint64_t* ctl) {
    f = findFlow();
    size_t best = 0;
    for (auto& [obj, st] : f.found) {
        size_t n = entries(q64(st + kActive)).size();
        if (!f.runner || n > best) f.runner = obj, f.state = st, best = n;
    }
    if (!f.runner) return f.why;
    if (!ctl) return "";
    for (uint64_t c : f.objs[kCtls])
        if (!*ctl && ctlOk(f.prog, c, f.runner)) *ctl = c;
    if (!*ctl) return "no flow controller (08d17348:T17881) of this runner checks out";
    if (!libProgram(f.thread, true)) return "the current script thread doesn't run the story program; try again";
    return g_vmSuspect ? "refused: an earlier script call faulted, the script thread is suspect" : "";
}

// IsRunning as 1 or 0, -1 when the call failed. No log lines, unlike running(): plugins ask this over and over.
int isRunning(const Flow& f, uint64_t ctl) {
    FnRef fn{kIsRunning, 0, f.prog};
    uint64_t r = 0;
    return scriptCall(f.thread, &fn, 1, &ctl, &r, 1) ? -1 : static_cast<uint8_t>(r) ? 1 : 0;
}

// Logs why an export failed when the reason is not the one it gave last ("" = it worked). True when it failed.
bool exportFailed(std::string& last, const char* fn, const std::string& why) {
    if (why != last && !why.empty()) vhLog("%s: %s", fn, why.c_str());
    last = why;
    return !why.empty();
}

// ---- Phone apps (phoneAppAdd) -----------------------------------------------
// The home screen's tiles are a list the cellphone script builds each time the phone opens, in a field of the
// UiHomeScreenApp object, and announces to the UI with _0x635B9DBEC306DF1D(address of a field), once per field it
// sets. Measured in game on Xbox Series 1.0.2.1 (the method is the one FruitBasket documents for the PS5 build):
//   list  {type, data, u32 count, u32 version}
//   data  {.., u32 length at +8, .., elements from +0x28}, room for 16
//   box   {type, tile}                       one per element
//   tile  {type, u32 app id, u32 label, u64 icon, flags}   icon = name64 of the tiled texture's name
// A tile of our own is one more tile and box, made with the VM's newobj and put at the end once the script has added
// its last one (SETTINGS): the UI then draws it and gives it focus like the others, and ITEM_FOCUSED on the CELLPHONE
// channel carries its id. The game names and launches only the apps of its own table: an unknown id has no name
// pill and LaunchFocusedApp opens nothing.
constexpr uint64_t kFieldChanged = 0x635B9DBEC306DF1Dull;
constexpr uint32_t kSettingsApp = 0xA4FEB6F7;  // joaat("settings")
constexpr int kMaxPhoneApps = 6;
constexpr uint32_t kPhoneQuiet = 20000;  // notices with a tile added and no list seen before the log says so
struct PhoneApp { uint32_t id; uint64_t icon; int shown; };
// A watcher runs on the game thread whose script made the call, beside the script thread: g_phoneMx holds all of the
// below but the two atomics. The watcher only tries the lock (a second notice meanwhile is let pass).
std::mutex g_phoneMx;
PhoneApp g_phoneApps[kMaxPhoneApps];
std::atomic<int> g_phoneAppN{0};
uint64_t g_phoneField = 0;           // where the list was last found: the field's object is new for each phone open
std::atomic<uint64_t> g_phoneAnnounce{0};  // a field to announce again from flowTick (no natives inside a watcher)
bool g_phoneBuilding = false;        // a list not yet ending in SETTINGS was seen: this open's list is a new one
bool g_phoneSaid = false;
uint32_t g_phoneNotices = 0;         // since the first tile was added, while no list has been seen

// Reading the phone for plugins (phoneHomeApps, phoneFocusedApp, the phone_select event): the same watcher also keeps the ids
// of the list it finds, and a second one watches the UI's event poll for the CELLPHONE channel's ITEM_FOCUSED and ITEM_SELECTED.
constexpr uint64_t kPollEvent = 0x0D8086C86FDC8EFCull;  // the UI's "next event" poll: (channel, &{event, param}) -> got one
constexpr uint32_t kCellphoneChannel = 0xC44A10D7, kItemFocused = 0x984750E7, kItemSelected = 0xB841988C;
constexpr int kHomeMax = 64;
std::atomic<bool> g_phoneRead{false};
uint32_t g_homeIds[kHomeMax], g_homeFlags[kHomeMax];  // the game's tiles of the list last seen and their flags words, under g_phoneMx
int g_homeN = 0;
std::atomic<uint32_t> g_phoneFocus{0}, g_phoneRawFocus{0}, g_phoneSelectOn{0}, g_phoneSelect{0};  // focus: the last home tile; raw: the last item of any screen
std::atomic<bool> g_phoneSelectNew{false}, g_phoneSelectHome{false};

struct PhoneList { uint64_t list, data, lastTile, boxType, countCell; uint32_t count, cap, lastId; bool ours; uint32_t ids[kHomeMax], flags[kHomeMax]; };
bool heapPtr(uint64_t v) { return v > 0x10000 && !(v & 7) && !(v >> 47); }

// Whether LIST reads as the app list: every element a box of one type holding a tile of one type.
bool phoneList(uint64_t list, PhoneList& s) {
    uint64_t l[3], d[2], box[2], tile[4], tileType = 0;
    if (!heapPtr(list) || !rd(list, l, sizeof(l)) || !heapPtr(l[1]) || !rd(l[1], d, sizeof(d))) return false;
    uint32_t count = static_cast<uint32_t>(l[2]), cap = static_cast<uint32_t>(d[1]);
    if (count < 1 || cap > 64 || count > cap) return false;
    s = {list, l[1], 0, 0, l[2], count, cap, 0, false};
    for (uint32_t i = 0; i < count; i++) {
        if (!rd(l[1] + 0x28 + 8ull * i, box, 8) || !heapPtr(box[0]) || !rd(box[0], box, sizeof(box)) || !heapPtr(box[1]) ||
            !rd(box[1], tile, sizeof(tile)))
            return false;
        if (i && ((box[0] & kHeaderMask) != s.boxType || (tile[0] & kHeaderMask) != tileType)) return false;
        s.boxType = box[0] & kHeaderMask, tileType = tile[0] & kHeaderMask, s.lastTile = box[1];
        s.lastId = static_cast<uint32_t>(tile[1]);
        if (i < kHomeMax) s.ids[i] = s.lastId, s.flags[i] = static_cast<uint32_t>(tile[3]);
        for (int a = 0; a < g_phoneAppN; a++) s.ours |= g_phoneApps[a].id == s.lastId;
    }
    return true;
}

void phoneSay(const char* why) {
    if (!g_phoneSaid) vhLog("phone apps: %s (logged once)", why);
    g_phoneSaid = true;
}

// The watcher's own cost with perf_log, logged every 10 s; both under g_phoneMx.
PerfStat g_phonePerf;
double g_phonePerfSince = 0;
struct PhonePerf {
    double t0;
    ~PhonePerf() {
        if (t0 == 0) return;
        const double t = perfMs();
        g_phonePerf.add(t - t0);
        if (g_phonePerfSince == 0) g_phonePerfSince = t0;
        if (t - g_phonePerfSince < 10000) return;
        vhLog("perf: phone apps watcher, %.0f s: %ld notices looked at, %.2f ms in all, avg %.4f ms, max %.3f",
              (t - g_phonePerfSince) / 1000.0, g_phonePerf.n, g_phonePerf.sum, g_phonePerf.avg(), g_phonePerf.max);
        g_phonePerf = PerfStat();
        g_phonePerfSince = t;
    }
};

// The UI's event poll: when it hands the phone script an event of the CELLPHONE channel, ITEM_FOCUSED carries the id of the
// tile that has focus and ITEM_SELECTED says one was chosen (flowTick makes the phone_select event of it).
void phonePoll(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    uint64_t cell[2];
    if (argc < 2 || !ret || !(ret[0] & 0xFF) || static_cast<uint32_t>(args[0]) != kCellphoneChannel || !rd(args[1], cell, sizeof(cell))) return;
    const uint32_t event = static_cast<uint32_t>(cell[0]), param = static_cast<uint32_t>(cell[1]);
    if (event == kItemFocused) {
        // The phone opens in the screen it was left in, and the items of its other screens (a message thread) come here too:
        // only a tile of the home list (the game's or a plugin's) counts as the focused app.
        bool tile = false;
        {
            std::lock_guard<std::mutex> lock(g_phoneMx);
            for (int i = 0; i < g_homeN; i++) tile |= g_homeIds[i] == param;
            for (int a = 0; a < g_phoneAppN; a++) tile |= g_phoneApps[a].id == param;
        }
        g_phoneRawFocus = param;
        if (tile) g_phoneFocus = param;
    } else if (event == kItemSelected) {
        g_phoneSelectOn = g_phoneFocus.load(), g_phoneSelect = param;
        g_phoneSelectHome = g_phoneRawFocus.load() == g_phoneFocus.load();  // the last item focused was a home tile
        g_phoneSelectNew = true;
    }
}

// After each "field changed" notice of a game script: find the list next to the announced cell, and when it is
// complete and has none of ours, add ours. Any check that fails leaves the game's memory as it was.
void phoneWatch(uint64_t, const uint64_t* args, int argc, const uint64_t*) {
    if ((!g_phoneAppN.load(std::memory_order_relaxed) && !g_phoneRead.load(std::memory_order_relaxed)) || argc < 1 || !heapPtr(args[0])) return;
    std::unique_lock<std::mutex> lock(g_phoneMx, std::try_to_lock);
    if (!lock.owns_lock() || !(g_phoneAppN || g_phoneRead)) return;
    PhonePerf perf{g_perfLog.load(std::memory_order_relaxed) ? perfMs() : 0};
    const uint64_t youngAt = reinterpret_cast<uint64_t>(pattern(P_YOUNG_SPACE).at);
    uint64_t around[65], field = 0, young = q64(youngAt);
    auto isYoung = [&](uint64_t p) { return p >= young && p - young < kYoungSize; };
    PhoneList s{};
    // The script announces every field of the UI's objects here, many times a second: only a cell that points into
    // the young space is looked at (a list being built is young), so most notices cost the one read of AROUND.
    if (rd(args[0] - 0x100, around, sizeof(around)))
        for (int i = 0; i < 65 && !field; i++)
            if (isYoung(around[i]) && phoneList(around[i], s)) field = args[0] - 0x100 + 8ull * i;
    if (field && g_phoneField && field != g_phoneField && q64(g_phoneField) == s.list) field = g_phoneField;
    if (!field) {
        if (!g_phoneField && ++g_phoneNotices == kPhoneQuiet)
            phoneSay("no app list seen yet in 20000 UI notices: the phone was not opened, or its list is not as expected");
        return;
    }
    g_phoneField = field;
    g_homeN = 0;  // the game's tiles: not the ones a plugin added
    for (uint32_t i = 0; i < s.count && i < kHomeMax; i++) {
        bool ours = false;
        for (int a = 0; a < g_phoneAppN; a++) ours |= g_phoneApps[a].id == s.ids[i];
        if (!ours) g_homeFlags[g_homeN] = s.flags[i], g_homeIds[g_homeN++] = s.ids[i];
    }
    if (!g_phoneAppN) return;  // only reading: nothing to add
    if (s.lastId != kSettingsApp) g_phoneBuilding = true;
    if (!g_phoneBuilding || s.ours || s.lastId != kSettingsApp) return;
    g_phoneBuilding = false;
    uint64_t last[4];
    if (g_vmSuspect || !rd(s.lastTile, last, sizeof(last))) return;
    const uint64_t tileType = last[0] & kHeaderMask;
    // The new tile and box are held only here until they are in the list: a collection would free or move them, so
    // nothing is written when the heap's collection count changed while they were made (as flowJump does).
    uint64_t block = reinterpret_cast<uint64_t>(vhGameBlock()), collections = block ? q64(block + kTlsHeap) + kHeapCollections : 0;
    if (!block || !readable(collections, 8)) return phoneSay("the VM heap's collection count is not readable, nothing added");
    int added = 0;
    for (int a = 0; a < g_phoneAppN; a++) {
        const uint64_t gc0 = q64(collections);
        uint64_t tile = newObj(tileType), box = tile ? newObj(s.boxType) : 0;
        young = q64(youngAt);
        if (tile && box && q64(collections) != gc0) {  // the field's young object may have moved too: the next open tries
            phoneSay("a garbage collection ran while a tile was made, nothing added this time");
            break;
        }
        // The allocations may have collected and moved things: read the list again through the field. Plain stores
        // are right only while everything written to is young (an old object would need the VM's card mark).
        PhoneList t{};
        if (!tile || !box || !phoneList(q64(field), t) || t.count != s.count + added || t.count >= t.cap ||
            (box > tile ? box - tile < 0x20 : tile - box < 0x10) || !isYoung(tile) || !isYoung(box) || !isYoung(t.list) ||
            !isYoung(t.data) || (q64(tile) & kHeaderMask) != tileType || (q64(box) & kHeaderMask) != s.boxType) {
            phoneSay("the app list was not as expected after allocating, nothing added");
            break;
        }
        const uint64_t id = g_phoneApps[a].id, counted = (((t.countCell >> 32) + 1) << 32) | (t.count + 1);
        if (!wr(tile + 8, &id, 8) || !wr(tile + 16, &g_phoneApps[a].icon, 8) || !wr(tile + 24, &last[3], 8) ||
            !wr(box + 8, &tile, 8) || !wr(t.data + 0x28 + 8ull * t.count, &box, 8) || !wr(t.list + 16, &counted, 8)) {
            phoneSay("writing a tile failed");
            break;
        }
        g_phoneApps[a].shown++;
        added++;
    }
    if (added) g_phoneAnnounce = field;
}

}  // namespace

void flowTick() {
    if (g_phoneSelectNew.exchange(false)) {  // an item of the phone was chosen: tell the plugins
        char json[80];
        snprintf(json, sizeof(json), "{\"focused\":%u,\"item\":%u,\"home\":%s}", g_phoneSelectOn.load(), g_phoneSelect.load(),
                 g_phoneSelectHome.load() ? "true" : "false");
        eventEmit("phone_select", json);
    }
    if (uint64_t field = g_phoneAnnounce.exchange(0)) {  // tiles were added: tell the UI, as the script does
        uint64_t ret[4] = {};
        NativeContext c{&field, ret, 1, 4};
        if (void* h = nativeHandler(kFieldChanged)) runHandler(h, &c);
    }
    armTick();
    // The stats-bus result one frame after B348, as the game's jump does (17ca1d94 f_124BBA 0x124D03..0x124DDF);
    // "flow pass" runs in the console fiber earlier in the same tick, so the first tick only arms it.
    for (auto it = g_stats.begin(); it != g_stats.end();) {
        if (!it->second) {
            (it++)->second = true;
            continue;
        }
        std::string e = native(kStatsResult, {it->first, 1, 0}),
                    s = "flow pass: stats bus D247(" + hex(it->first) + ", 1, 0) " + (e.empty() ? "sent" : e);
        consolePrint(s);
        vhLog("%s", s.c_str());
        it = g_stats.erase(it);
    }
    if (!g_jump.on) return;
    PendingJump& j = g_jump;
    std::string frames = std::to_string(j.polls++);  // the first poll is in the frame the jump started
    auto say = [](const std::string& s) {
        consolePrint("flow jump: " + s);
        vhLog("flow jump: %s", s.c_str());
    };
    if (!ctlOk(j.prog, j.ctl, j.runner)) {
        j.on = false;
        return say("the controller no longer checks out after " + frames + " frames: stopped watching, nothing touched");
    }
    if (q8(j.ctl + kCtlBusy)) {
        if (j.polls <= j.timeout) {
            if (j.polls % kReportEvery == 0) say("busy for " + frames + " frames: " + jobState(j.prog, j.applier, j.service));
            return;
        }
        j.on = false;
        return say("still busy after " + frames + " frames: " + jobState(j.prog, j.applier, j.service) +
                   "; stopped watching, nothing touched");
    }
    j.on = false;
    uint64_t th = scriptThread(), ctx = q64(j.runner + kRunnerContext);
    size_t after = is(ctx, typeRecord(j.prog, kStateType)) ? entries(q64(ctx + kActive)).size() : 0;
    std::string run = th && libProgram(th, true) ? running(th, j.prog, j.ctl) : "unknown (no story script thread)";
    say("done after " + frames + " frames: IsRunning " + run + ", active nodes " + std::to_string(j.activeBefore) +
        " -> " + std::to_string(after) + ", runner context " + (ctx != j.ctxBefore ? "changed " : "unchanged ") +
        hex(j.ctxBefore) + " -> " + hex(ctx));
    // Ended in its first frame with the flow stopped = refused or failed (jumpcall.md 4); with restart=1, a plan that
    // failed later (f_703f7d's null-context exit 0x7040E8 skips its restart block). With restart=0 a jump that
    // finished at once also lands here; StartFlow is then what the game's own launcher does after its skip.
    if (run == "false" && (j.polls == 1 || j.restart)) {
        std::string e = call(th, j.prog, kStartFlow, {j.ctl});
        say(e.empty() ? "the flow was left stopped: StartFlow called, IsRunning " + running(th, j.prog, j.ctl)
                      : "the flow was left stopped and StartFlow failed: " + e);
    }
}

// The story cheat "playercash" (+$250,000), by running its body: program 0xC3607FD5 (file cb466d0841607aec; 729 of
// the 745 programs import it) f_40ff1(cheat, true). Its only use of the cheat object is the transaction context
// at VM field +576 (an 08d17348:T28219, implemented by T422 / T14017), so any live cheat menu object (T829, 0x260
// bytes) will do. larp ran the same body in game on 2026-12-08: $9 -> $20,000, the carried cash's cap.
// "" when it ran, else why not.
std::string storyCash() {
    constexpr uint32_t kCheatProgram = 0xC3607FD5, kCheatType = 829, kCashBody = 0x40FF1;
    constexpr uint32_t kCheatCtx = 8 + 576, kCtxTypes[] = {422, 14017};
    if (!storyLayoutKnown()) return "cash does not know this game build's programs";
    if (std::string off = patternNeed({P_SCRIPT_CALL, P_OLD_SPACE, P_YOUNG_SPACE}); !off.empty())
        return "cash is " + off;
    uint64_t thread = scriptThread();
    if (!thread) return "no script thread here";
    uint64_t cheat = importOf(q64(thread + 0x20), kCheatProgram), lib = libProgram(thread, true);
    if (!cheat || !lib)  // calling into the VM on a thread that doesn't import the program faults
        return "the current script thread doesn't import the cheat program; try again";
    uint64_t rec = typeRecord(cheat, kCheatType), obj = 0;
    scanHeaps([&](uint64_t o, uint64_t h) {
        if (obj || h != rec) return;
        uint64_t ctx = q64(o + kCheatCtx);
        for (uint32_t t : kCtxTypes)
            if (is(ctx, typeRecord(lib, t))) obj = o;
    });
    if (!obj) return "no cheat menu object in the script heaps";
    vhLog("cash: cheat object 0x%llX", static_cast<unsigned long long>(obj));
    uint64_t ret = 0;
    return call(thread, cheat, kCashBody, {obj, 1}, &ret, 1);
}

// A new VM array of LENGTH elements of type ELEM, made by the VM's own array helper; 0 if it faulted (the heap may be
// half-updated then, so every later VM call is refused).
uint64_t newArrayGuarded(uint32_t length, uint64_t elem) {
    __try {
        return reinterpret_cast<uint64_t (*)(uint32_t, uint32_t, uint64_t)>(pattern(P_NEW_ARRAY).at)(length, length, elem);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_vmSuspect = true;
        vhLog("award grant: new_array faulted 0x%08X: the script thread is suspect, every later flow call is refused", GetExceptionCode());
        return 0;
    }
}

// An award the way the game's scripts give one (research 2026-12-18, vicemenu-lane's B18 and vh-reach): its one grant
// native, _0xD164F9540BA81328(inventory id, request). The request is a VM object of 48391b87:T3079, which the native's
// worker (game+0x3EABFC0) takes only with that type's identity hash, filled as 08d17348 f_57101a fills it: VM +0 the
// reason (0x43B7248B, the one it puts for none), +8 a value (0), +12 the award, +16 an array of T1626 {attribute,
// value as float bits, u8 0}, +24 none. A cash award reads its amount from attribute 0x5A4BCFC9 (0xFE3D7BB4 the
// wallet); an award that gives items (clothing: vh-reach) takes none. Its transaction id, or 0 and WHY.
uint32_t grantAward(uint32_t inventory, uint32_t award, const GrantAttr* attrs, int n, std::string& why) {
    constexpr uint32_t kProgram = 0x48391B87, kRequestType = 3079, kAttrType = 1626;
    constexpr uint64_t kRequestHash = 0xC2C570759322BA5Bull, kAttrHash = 0x66ACC9FF61642ACBull, kGrant = 0xD164F9540BA81328ull;
    const uint32_t reason = 0x43B7248B, zero = 0;
    if (n < 0 || n > 16 || (n && !attrs)) return why = "bad attributes", 0;
    if (!storyLayoutKnown()) return why = "this game build's programs are not known", 0;
    if (std::string off = patternNeed({P_NEWOBJ, P_NEW_ARRAY, P_YOUNG_SPACE}); !off.empty()) return why = off, 0;
    if (g_vmSuspect) return why = "an earlier script call faulted, the script thread is suspect", 0;
    const uint64_t thread = scriptThread(), lib = thread ? libProgram(thread, true) : 0;
    const uint64_t prog = lib ? importOf(lib, kProgram) : 0;
    if (!prog) return why = "program 48391B87 not found through the script thread's imports", 0;
    const uint64_t rec = typeRecord(prog, kRequestType), elem = typeRecord(prog, kAttrType);
    if (q64(rec + kRecHash) != kRequestHash || q64(elem + kRecHash) != kAttrHash) return why = "the grant request's types are not as expected", 0;
    void* h = nativeHandler(kGrant);
    if (!h) return why = "the grant native is not in this build", 0;
    // The request and its array are held only here: a collection would move or free them, so nothing is sent when
    // the heap's collection count changed while they were made (as the phone tiles do).
    const uint64_t block = reinterpret_cast<uint64_t>(vhGameBlock()), collections = block ? q64(block + kTlsHeap) + kHeapCollections : 0;
    if (!block || !readable(collections, 8)) return why = "the VM heap's collection count is not readable", 0;
    const uint64_t gc0 = q64(collections), req = newObj(rec), arr = req ? newArrayGuarded(static_cast<uint32_t>(n), elem) : 0;
    const uint64_t young = q64(reinterpret_cast<uint64_t>(pattern(P_YOUNG_SPACE).at));
    auto isYoung = [&](uint64_t p) { return p >= young && p - young < kYoungSize; };
    if (!req || !arr) return why = "making the request failed", 0;
    if (q64(collections) != gc0) return why = "a garbage collection ran while the request was made", 0;
    // plain stores are right only while both are young (an old object would need the VM's card mark)
    if (!is(req, rec) || !isYoung(req) || !isYoung(arr) || q32(arr + 8) != static_cast<uint32_t>(n) || q32(arr + 0x10) != 12)
        return why = "the request or its array is not as expected (array length " + std::to_string(q32(arr + 8)) + ", element size " +
                     std::to_string(q32(arr + 0x10)) + ")", 0;
    if (!wr(req + 8, &reason, 4) || !wr(req + 16, &zero, 4) || !wr(req + 20, &award, 4) || !wr(req + 24, &arr, 8))
        return why = "writing the request failed", 0;
    const uint8_t flag = 0;
    for (int i = 0; i < n; i++)
        if (!wr(arr + 0x28 + i * 12, &attrs[i].attribute, 4) || !wr(arr + 0x2C + i * 12, &attrs[i].value, 4) || !wr(arr + 0x30 + i * 12, &flag, 1))
            return why = "writing the request failed", 0;
    uint64_t args[2] = {inventory, req}, ret[4] = {};
    NativeContext c{args, ret, 2, 4};
    if (DWORD x = runHandler(h, &c)) return why = "the grant native faulted " + hex(x), 0;
    vhLog("award grant: award 0x%08X (%d attributes) into inventory %u: transaction 0x%08X", award, n, inventory, static_cast<uint32_t>(ret[0]));
    if (!static_cast<uint32_t>(ret[0])) why = "the game made no transaction (0)";
    return static_cast<uint32_t>(ret[0]);
}

// The story exports run the game's script VM and share this file's statics with the tick: script thread only.
VH_API BOOL addStoryCash() {
    if (!onScriptThread()) return vhLog("addStoryCash: refused off the script thread"), FALSE;
    std::string e = storyCash();
    if (!e.empty()) vhLog("addStoryCash: %s", e.c_str());
    return e.empty() ? TRUE : FALSE;
}

// The console's `flow` command for plugins: LINE is what follows "flow" ("" for the status, "active 300", "pass
// 0x1234ABCD"). The output lines go into OUT ('\n' between them, cut to CAP); returns 1 when no line is an error.
VH_API int flowRun(const char* line, char* out, int cap) {
    if (!onScriptThread()) {
        if (out && cap > 0) snprintf(out, cap, "refused: flowRun is for the script thread");
        return 0;
    }
    std::vector<std::string> t{"flow"};
    std::string cur;
    for (const char* p = line ? line : ""; ; p++) {
        if (*p && *p != ' ' && *p != '\t') { cur += *p; continue; }
        if (!cur.empty()) t.push_back(cur), cur.clear();
        if (!*p) break;
    }
    std::string all;
    int ok = 1;
    for (auto& l : flowCommand(t)) {
        if (!l.second) ok = 0;
        all += (all.empty() ? "" : "\n") + l.first;
    }
    if (out && cap > 0) snprintf(out, static_cast<size_t>(cap), "%s", all.c_str());
    return ok;
}

VH_API BOOL getFlowState(VhFlow* out) {
    static std::string last;
    if (!out) return FALSE;
    *out = {};
    if (!onScriptThread()) return FALSE;
    Flow f;
    uint64_t ctl = 0;
    std::string why = storyFlow(f, &ctl);
    int run = why.empty() ? isRunning(f, ctl) : -1;
    if (why.empty() && run < 0) why = "IsRunning could not be called";
    if (exportFailed(last, "getFlowState", why)) return FALSE;
    *out = {run, q8(f.runner + kRunnerTicking) != 0, q8(ctl + kCtlBusy) != 0, static_cast<int>(activeNodes(f).size())};
    return TRUE;
}

VH_API BOOL setFlowRunning(BOOL run) {
    static std::string last;
    // StopFlow clears the runner's ticking byte too (seen in game 2026-12-14), so a start after our own stop would look
    // like a start under a mission: this says we stopped a ticking flow. Gone once the flow is seen running again.
    static bool stoppedHere;
    if (!onScriptThread()) return FALSE;
    Flow f;
    uint64_t ctl = 0;
    std::string why = storyFlow(f, &ctl);
    int now = why.empty() ? isRunning(f, ctl) : -1;
    if (now == 1) stoppedHere = false;  // started again by anyone (the console, a jump, a load): not ours any more
    const bool ticking = why.empty() && q8(f.runner + kRunnerTicking) != 0;
    if (why.empty() && now < 0) why = "IsRunning could not be called";
    else if (why.empty() && now == (run ? 1 : 0)) return exportFailed(last, "setFlowRunning", ""), TRUE;
    else if (why.empty() && (g_jump.on || q8(ctl + kCtlBusy))) why = "a flow jump is running: refused";
    else if (why.empty() && run && !stoppedHere && !ticking)
        why = "the runner is paused (a mission is probably in progress): StartFlow refused";
    if (exportFailed(last, "setFlowRunning", why)) return FALSE;
    std::string e = call(f.thread, f.prog, run ? kStartFlow : kStopFlow, {ctl});
    now = e.empty() ? isRunning(f, ctl) : -1;
    vhLog("setFlowRunning: %s %s, IsRunning %d", run ? "StartFlow" : "StopFlow", e.empty() ? "done" : e.c_str(), now);
    if (e.empty()) stoppedHere = !run && now == 0 && ticking;  // stopped under a mission: its start stays refused
    return now == (run ? 1 : 0);
}

VH_API int getFlowActiveNodes(uint32_t* out, int cap) {
    static std::string last;
    Flow f;
    if (!onScriptThread() || exportFailed(last, "getFlowActiveNodes", storyFlow(f, nullptr))) return -1;
    std::vector<Active> act = activeNodes(f);
    for (int i = 0; out && i < cap && i < static_cast<int>(act.size()); i++) out[i] = act[i].node;
    return static_cast<int>(act.size());
}

std::vector<std::pair<std::string, bool>> flowCommand(const std::vector<std::string>& t) {
    std::vector<std::pair<std::string, bool>> out;
    std::string sub = t.size() > 1 ? t[1] : "";
    for (auto& c : sub) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (sub == "arm" && t.size() <= 3 && (t.size() == 2 || _stricmp(t[2].c_str(), "clear") == 0)) {
        if (t.size() == 3) g_armed.clear();
        std::string line = g_armed.empty() ? "no node armed" : "armed:";
        for (auto& a : g_armed) line += " " + hex(a.node) + (a.code ? " (code " + std::to_string(a.code) + ")" : "");
        return out.push_back({line, true}), out;
    }
    Flow f = findFlow();
    size_t best = 0;
    std::string all;
    for (auto& [obj, st] : f.found) {  // the story flow is the big one; side flows hold a handful of nodes
        size_t n = entries(q64(st + kActive)).size();
        all += " " + hex(obj) + ":" + std::to_string(n);
        if (!f.runner || n > best) f.runner = obj, f.state = st, best = n;
    }
    out.push_back({"program " + hex(f.prog) + "  runner type rec " + hex(f.rec[0]) + " (hash " + hex(q64(f.rec[0] + 0x10)) +
                       ")  state rec " + hex(f.rec[1]) + "  provider rec " + hex(f.rec[2]), true});
    if (!f.runner) return out.push_back({f.why, false}), out;
    std::vector<Active> act = activeNodes(f);
    out.push_back({"runner " + hex(f.runner) + "  state " + hex(f.state) + "  active nodes " + std::to_string(act.size()) +
                       "  (runners:" + all + "; the biggest is used)", true});
    // Up front, so no step of these is printed as if it ran ("flow ctl" still shows IsRunning as refused).
    if (g_vmSuspect && (sub == "stop" || sub == "start" || sub == "jump" || sub == "pass" || sub == "post" ||
                        sub == "arm"))
        return out.push_back({"refused: an earlier script call faulted, the script thread is suspect", false}), out;
    if (sub == "active" || sub == "finished") {
        uint64_t n = 300;
        if (t.size() > 2) num(t[2], n);
        std::vector<Active> ids = act;
        if (sub == "finished") {
            uint64_t dict = q64(f.state + kFinished);
            if (!dictionary(dict))
                return out.push_back({"the finished dictionary " + hex(dict) + " is not a Dictionary", false}), out;
            ids = entries(dict);
            out.push_back({"runner " + hex(f.runner) + "  state " + hex(f.state) + "  finished nodes " +
                               std::to_string(ids.size()), true});
        }
        std::string line;
        for (size_t i = 0; i < ids.size() && i < n; i++) {
            char b[32];
            snprintf(b, sizeof(b), "%08X ", ids[i].node);
            line += b;
            if (line.size() > 90) out.push_back({line, true}), line.clear();
        }
        if (!line.empty()) out.push_back({line, true});
        if (ids.size() > n)
            out.push_back({"(listed " + std::to_string(n) + " of " + std::to_string(ids.size()) + ": give a larger N)",
                           false});
    } else if (sub == "node") {
        uint64_t node = 0;
        if (t.size() < 3 || !num(t[2], node, 16)) return out.push_back({"flow node NODE", false}), out;
        auto a = std::find_if(act.begin(), act.end(), [&](const Active& x) { return x.node == static_cast<uint32_t>(node); });
        if (a == act.end()) return out.push_back({"node " + hex(node) + " is not active", false}), out;
        std::string ty = typeOf(a->value);
        out.push_back({"node " + hex(node) + "  value " + hex(a->value) + "  type " +
                           (ty.empty() ? "record " + hex(q64(a->value) & kHeaderMask) + " (not resolvable)" : ty), true});
        for (uint64_t row = 0; row < 2; row++) {
            std::string line = row ? "+0x20" : "+0x00";
            for (uint64_t k = 0; k < 4; k++) line += " " + hex(q64(a->value + row * 32 + k * 8));
            out.push_back({line, true});
        }
    } else if (sub == "ctl" || sub == "stop" || sub == "start" || sub == "jump") {
        uint64_t ctl = 0;
        for (uint64_t c : f.objs[kCtls])
            if (!ctl && ctlOk(f.prog, c, f.runner)) ctl = c;
        if (!ctl)
            return out.push_back({"no flow controller (08d17348:T17881) of this runner checks out (" +
                                      std::to_string(f.objs[kCtls].size()) + " candidates)", false}), out;
        if (!libProgram(f.thread, true))  // calling into the VM on a thread that doesn't import the program faults
            return out.push_back({"the current script thread doesn't run the story program; try again", false}), out;
        uint64_t api = q64(ctl + kCtlApi);
        std::string line = "controller " + hex(ctl) + "  busy " + std::to_string(q8(ctl + kCtlBusy)) + "  +57 " +
                           std::to_string(q8(ctl + 57)) + "  +58 " + std::to_string(q8(ctl + 58)) + "  IsRunning " +
                           running(f.thread, f.prog, ctl) + "  api " + hex(api) + "  api context " +
                           hex(q64(api + kApiContext)) + "  runner context " + hex(q64(f.runner + kRunnerContext));
        vhLog("flow: %s", line.c_str());
        out.push_back({line, true});
        if (sub == "stop" || sub == "start") {
            std::string e = call(f.thread, f.prog, sub == "stop" ? kStopFlow : kStartFlow, {ctl});
            line = (sub == "stop" ? "StopFlow " : "StartFlow ") + (e.empty() ? "done" : e) + ", IsRunning " +
                   running(f.thread, f.prog, ctl);
            vhLog("flow: %s", line.c_str());
            out.push_back({line, e.empty()});
        } else if (sub == "jump") {
            uint64_t flags = 30, restart = 1, timeout = 18000, v = 0;
            bool bad = false;
            std::vector<uint64_t> ids;
            auto opt = [](const std::string& s, const char* key, uint64_t& o) {
                size_t k = strlen(key);
                return s.size() > k && _strnicmp(s.c_str(), key, k) == 0 && num(s.substr(k), o);
            };
            for (size_t i = 2; i < t.size(); i++) {
                if (opt(t[i], "flags=", flags) || opt(t[i], "restart=", restart) || opt(t[i], "timeout=", timeout)) continue;
                bad |= !num(t[i], v, 16) || v > 0xFFFFFFFF;
                ids.push_back(v);
            }
            if (bad || ids.empty() || restart > 1 || flags > 0xFFFFFFFF)
                return out.push_back({"flow jump NODE [NODE...] [flags=30] [restart=0|1] [timeout=18000]   "
                                      "(triggers real autosaves: back up saves first; jump from free roam)",
                                      false}),
                       out;
            if (g_jump.on) return out.push_back({"a jump is still being watched: wait for its result", false}), out;
            startJump(f, ctl, ids, flags, restart, timeout, out);
        }
    } else if (sub == "guid" || sub == "pass") {
        uint64_t node = 0, code = 0;
        if (t.size() < 3 || !num(t[2], node, 16) || node > 0xFFFFFFFF || t.size() > (sub == "pass" ? 4u : 3u) ||
            (t.size() > 3 && !num(t[3], code)))
            return out.push_back({sub == "guid" ? "flow guid NODE"
                                                : "flow pass NODE [CODE]   (CODE 0..4: completed or option1 .. option5)",
                                  false}), out;
        if (std::none_of(act.begin(), act.end(), [&](const Active& x) { return x.node == node; }))
            return out.push_back({"node " + hex(node) + " is not active", false}), out;
        if (sub == "guid") {
            Content c = contentOf(f, static_cast<uint32_t>(node));
            if (!c.beh) return out.push_back({c.why, false}), out;
            out.push_back({describe(c, static_cast<uint32_t>(node)), true});
            if (!c.type) out.push_back({c.why, false});
            return out;
        }
        if (g_jump.on) return out.push_back({"a jump is being watched: wait for its result", false}), out;
        // A stale runner left in the heap (e.g. from before a load) would get the result instead of the live one, and
        // the handler's content-off and completion writes are global (keyed by GUID / name).
        if (f.found.size() != 1)
            return out.push_back({"more than one runner found (" + all.substr(1) + "): refused, nothing done", false}), out;
        for (uint64_t c : f.objs[kCtls])
            if (ctlOk(f.prog, c, f.runner) && q8(c + kCtlBusy))
                return out.push_back({"the flow controller is busy (a jump is running): refused", false}), out;
        if (!libProgram(f.thread, true))  // calling into the VM on a thread that doesn't import the program faults
            return out.push_back({"the current script thread doesn't run the story program; try again", false}), out;
        // A result given to a mission whose script runs is stored but not applied, and the mission goes on under it.
        if (!q8(f.runner + kRunnerTicking))
            return out.push_back({"the runner is paused (a mission is probably in progress): refused, nothing done", false}), out;
        passResult(f, static_cast<uint32_t>(node), code, out);
    } else if (sub == "arm") {
        uint64_t code = 0, v = 0;
        bool bad = false;
        std::vector<uint32_t> ids;
        for (size_t i = 2; i < t.size(); i++) {
            if (t[i].size() > 5 && _strnicmp(t[i].c_str(), "code=", 5) == 0 && num(t[i].substr(5), code)) continue;
            bad |= !num(t[i], v, 16) || v > 0xFFFFFFFF;
            ids.push_back(static_cast<uint32_t>(v));
        }
        if (bad || ids.empty() || code > 4)
            return out.push_back({"flow arm NODE [NODE...] [code=0..4]  |  flow arm  |  flow arm clear", false}), out;
        // The same runner rule as "flow pass": a stale runner would get the results.
        if (f.found.size() != 1)
            return out.push_back({"more than one runner found (" + all.substr(1) + "): refused, nothing armed", false}), out;
        g_armFlow = f;
        for (uint32_t id : ids) {
            auto a = std::find_if(g_armed.begin(), g_armed.end(), [&](const Armed& x) { return x.node == id; });
            if (a != g_armed.end()) a->code = code;
            else g_armed.push_back({id, code});
        }
        std::string line = "armed:";
        for (auto& a : g_armed) line += " " + hex(a.node);
        out.push_back({line + "  (each is passed on the first frame it is active and waiting for its result while the "
                              "runner ticks; arm again after loading a save)", true});
    } else if (sub == "post") {
        uint64_t node = 0, port = 0, kind = 0;
        if (t.size() < 4 || !num(t[2], node, 16) || !num(t[3], port) || (t.size() > 4 && !num(t[4], kind)))
            return out.push_back({"flow post NODE PORT [KIND]   (port: a joaat output name, e.g. completed 0x362E5B2F)", false}), out;
        bool found = false;
        for (auto& a : act) found |= a.node == static_cast<uint32_t>(node);
        if (!found) return out.push_back({"node " + hex(node) + " is not active: the runner would ignore it", false}), out;
        // Whether events queued on a stopped runner survive the jump's Initialize is not decoded (jumpruntime.md (e)).
        if (g_jump.on) return out.push_back({"a jump is being watched: wait for its result", false}), out;
        if (!libProgram(f.thread, true))  // calling into the VM on a thread that doesn't import the program faults
            return out.push_back({"the current script thread doesn't run the story program; try again", false}), out;
        if (!q8(f.runner + kRunnerTicking))  // it would sit in the queue until the mission ends
            return out.push_back({"the runner is paused (a mission is probably in progress): refused, nothing done", false}), out;
        FnRef fn{kPostNodeEvent, 0, f.prog};
        uint64_t args[3] = {f.runner, (node & 0xFFFFFFFF) | (kind << 32), port & 0xFFFFFFFF};
        DWORD x = scriptCall(f.thread, &fn, 3, args);
        out.push_back({x == kNoResult ? "PostNodeEvent did not return: the script thread is suspect (reload the game)"
                       : x        ? "PostNodeEvent faulted " + hex(x)
                                  : "posted {node " + hex(node) + ", kind " + std::to_string(kind) + ", port " + hex(port) +
                                 "}: applies on the runner's next tick",
                       !x});
        vhLog("flow post node %08llX kind %llu port %08llX -> %s", node, kind, port, x ? "fault" : "ok");
    }
    return out;
}

VH_API BOOL phoneAppAdd(uint32_t id, uint64_t icon) {
    if (!id || !storyLayoutKnown() || !patternNeed({P_NEWOBJ, P_YOUNG_SPACE}).empty()) return FALSE;  // the phone list's layout
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int a = 0; a < g_phoneAppN; a++)
        if (g_phoneApps[a].id == id) return g_phoneApps[a].icon = icon, TRUE;
    if (g_phoneAppN == kMaxPhoneApps || !nativeWatch(kFieldChanged, &phoneWatch)) return FALSE;
    g_phoneApps[g_phoneAppN] = {id, icon, 0};
    g_phoneAppN++;
    return TRUE;
}

VH_API BOOL phoneAppRemove(uint32_t id) {
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int a = 0; a < g_phoneAppN; a++)
        if (g_phoneApps[a].id == id) return g_phoneApps[a] = g_phoneApps[g_phoneAppN - 1], g_phoneAppN--, TRUE;
    return FALSE;
}

VH_API int phoneAppShown(uint32_t id) {
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int a = 0; a < g_phoneAppN; a++)
        if (g_phoneApps[a].id == id) return g_phoneApps[a].shown;
    return -1;
}

// The ids of the game's tiles on the phone's home screen, as the list was last seen (the game builds it each time the phone
// opens): up to CAP of them into OUT, and the number there are (count with CAP 0). 0 until the phone has been opened, -1 when
// this build's phone is not known or this is not the script thread (the first call starts the looking).
VH_API int phoneHomeApps(uint32_t* out, int cap) {
    if (cap < 0 || (cap && !out) || !storyLayoutKnown() || !patternNeed({P_YOUNG_SPACE}).empty()) return -1;
    if (!g_phoneRead && !(nativeWatch(kFieldChanged, &phoneWatch) && nativeWatch(kPollEvent, &phonePoll))) return -1;
    g_phoneRead = true;
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int i = 0; i < cap && i < g_homeN; i++) out[i] = g_homeIds[i];
    return g_homeN;
}

// The game's tiles on the phone's home screen with their flags words, copied together in one pass: up to CAP of each into IDS
// and FLAGS (the same order as phoneHomeApps), and how many tiles there are (call it with CAP 0 to count). Bit 0 of a flags word is
// the red notification badge (seen on 3 of the 10 tiles of a new story game: messages, fitness, social media); the other bits are
// not known. As phoneHomeApps otherwise.
VH_API int phoneHomeStatus(uint32_t* ids, uint32_t* flags, int cap) {
    if (cap < 0 || (cap && (!ids || !flags)) || !storyLayoutKnown() || !patternNeed({P_YOUNG_SPACE}).empty()) return -1;
    if (!g_phoneRead && !(nativeWatch(kFieldChanged, &phoneWatch) && nativeWatch(kPollEvent, &phonePoll))) return -1;
    g_phoneRead = true;
    std::lock_guard<std::mutex> lock(g_phoneMx);
    for (int i = 0; i < cap && i < g_homeN; i++) ids[i] = g_homeIds[i], flags[i] = g_homeFlags[i];
    return g_homeN;
}

// The tile that has focus on the phone's home screen (its app id), 0 when none has been seen. The first call starts the
// looking; -1 values are not used: 0 also means this build's phone is not known.
VH_API uint32_t phoneFocusedApp() {
    if (!storyLayoutKnown() || !patternNeed({P_YOUNG_SPACE}).empty()) return 0;
    if (!g_phoneRead && !(nativeWatch(kFieldChanged, &phoneWatch) && nativeWatch(kPollEvent, &phonePoll))) return 0;
    g_phoneRead = true;
    return g_phoneFocus;
}

// reloadPlugins: the plugins that added the tiles are about to be unloaded (watchersDrop takes the watcher).
void phoneAppsDrop() {
    std::lock_guard<std::mutex> lock(g_phoneMx);
    g_phoneRead = false, g_homeN = 0, g_phoneFocus = 0, g_phoneSelectNew = false;
    g_phoneAppN = 0, g_phoneAnnounce = 0, g_phoneNotices = 0;
}

// selftest: how many tiles LIST holds as the app list (0 when it does not read as one), and the last one's id.
int phoneListCount(uint64_t list, uint32_t* lastId) {
    PhoneList s{};
    if (!phoneList(list, s)) return 0;
    if (lastId) *lastId = s.lastId;
    return static_cast<int>(s.count);
}

// ---- Script access (scriptList, scriptStatics, scriptFunctionCall, scriptNativeAs) ------------------------------
// The running scripts come from the game's own iterator natives. A thread id goes to its thread object (the wrapper)
// the way IS_THREAD_ACTIVE's handler does it: its call at +0x1A to a check (game+0x20F2E30 on 1.0.2.1) whose two
// calls turn the id into a handle (+0x12) and the handle into the wrapper (+0x1D). The wrapper keeps the script's hash
// at +0x2B8, its root program at +0x270 and its statics block at +0x2C0, the block the VM's static loads read (cases
// 90 to 97: the block plus the module's static offset, +0xC of its entry in the root program's imports). The VM
// thread running now (TLS +0x1478) points at its own wrapper at +8, which is where natives read "this thread" from
// (GET_ID_OF_THIS_THREAD, GET_HASH_OF_THIS_SCRIPT_NAME). Measured in game on 1.0.2.1, 2026-12-18.
namespace {
constexpr uint64_t kIterReset = 0x232797B2C6C7D147ull, kIterNext = 0x817C8283C31C04E9ull, kHashOfThread = 0xCA4D7C2F8DB34762ull,
                   kIsThreadActive = 0x27059BE8B91651C9ull;
struct ThreadLookup { void (*idToHandle)(uint32_t*, uint32_t); uint64_t (*handleToWrapper)(uint32_t); };
const ThreadLookup& threadLookup() {
    static const ThreadLookup t = [] {
        ThreadLookup r{};
        static const uint8_t kHead[] = {0x56, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x74, 0x24, 0x24, 0x89, 0xD3, 0x89, 0xCA, 0x48, 0x89, 0xF1, 0xE8};
        auto target = [](uint64_t call) { int32_t d = static_cast<int32_t>(q32(call + 1)); return call + 5 + d; };
        const uint64_t h = reinterpret_cast<uint64_t>(nativeHandler(kIsThreadActive));
        if (!h || q8(h + 0x1A) != 0xE8) return r;
        const uint64_t f = target(h + 0x1A);
        uint8_t b[sizeof(kHead)];
        if (!rd(f, b, sizeof(b)) || memcmp(b, kHead, sizeof(kHead)) || q8(f + 0x1D) != 0xE8) return r;
        r.idToHandle = reinterpret_cast<void (*)(uint32_t*, uint32_t)>(target(f + 0x12));
        r.handleToWrapper = reinterpret_cast<uint64_t (*)(uint32_t)>(target(f + 0x1D));
        return r;
    }();
    return t;
}
uint64_t wrapperGuarded(const ThreadLookup& l, uint32_t id) {
    __try {
        uint32_t handle = 0;
        l.idToHandle(&handle, id);
        return handle ? l.handleToWrapper(handle) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
// Thread ID's wrapper, 0 when it isn't running or isn't laid out as measured (its program must carry its hash)
uint64_t wrapperOf(uint32_t id) {
    const ThreadLookup& l = threadLookup();
    if (!id || !l.idToHandle || !knownBuild()) return 0;
    const uint64_t w = wrapperGuarded(l, id), prog = w && readable(w + 0x2C0, 8) ? q64(w + 0x270) : 0;
    return prog && readable(prog + 0x148, 8) && q32(prog + 0x10) == q32(w + 0x2B8) && q64(w + 0x2C0) ? w : 0;
}
// PROG's import entry for MODULE (0: PROG itself, entry 0); 0 when it doesn't import it
uint64_t importEntry(uint64_t prog, uint32_t module) {
    const uint64_t tab = q64(prog + 0x148);
    const uint32_t n = q32(prog + 0x144);
    if (!tab || !n) return 0;
    if (!module) return tab;
    for (uint32_t i = 0; i < n && i < 512; i++)
        if (q32(tab + i * 24ull + 8) == module) return tab + i * 24ull;
    return 0;
}
}  // namespace

VH_API int scriptList(uint32_t* ids, uint32_t* hashes, int cap) {
    if (!onScriptThread() || !knownBuild() || cap < 0 || (cap && !ids)) return -1;
    nativeInit(kIterReset), nativeCall();
    int n = 0;
    for (int guard = 0; guard < 1024; guard++) {
        nativeInit(kIterNext);
        const uint32_t id = static_cast<uint32_t>(nativeCall()[0]);
        if (!id) break;
        if (n < cap) {
            ids[n] = id;
            if (hashes) nativeInit(kHashOfThread), nativePush64(id), hashes[n] = static_cast<uint32_t>(nativeCall()[0]);
        }
        n++;
    }
    return n;
}

VH_API void* scriptStatics(uint32_t threadId, uint32_t module) {
    const uint64_t w = wrapperOf(threadId), e = w ? importEntry(q64(w + 0x270), module) : 0;
    return e ? reinterpret_cast<void*>(q64(w + 0x2C0) + q32(e + 0xC)) : nullptr;
}

VH_API BOOL scriptFunctionCall(uint32_t program, uint32_t offset, const uint64_t* args, int argc, uint64_t* ret, int retc) {
    g_lastFunctionCall = kVmSuspect + 1;
    if (!onScriptThread() || !knownBuild() || argc < 0 || argc > 64 || (argc && !args) || retc < 0 || retc > 16 || (retc && !ret))
        return FALSE;
    if (!pattern(P_SCRIPT_CALL).at) return vhLog("scriptFunctionCall: %s", patternNeed({P_SCRIPT_CALL}).c_str()), FALSE;
    const uint64_t thread = scriptThread(), root = thread ? q64(thread + 0x20) : 0;
    const uint64_t e = root ? importEntry(root, program) : 0, prog = e ? q64(e) : 0;
    if (!prog) return vhLog("scriptFunctionCall: program %08X isn't imported by the script ViceHook runs in", program), FALSE;
    FnRef fn{offset, 0, prog};
    const DWORD x = scriptCall(thread, &fn, static_cast<uint32_t>(argc), args, ret, static_cast<uint32_t>(retc));
    g_lastFunctionCall = x;
    if (x) vhLog("scriptFunctionCall: 0x%X in %08X %s", offset, program, x == kVmSuspect ? "refused: an earlier call faulted" : x == kNoResult ? "did not return" : "faulted");
    return x ? FALSE : TRUE;
}

VH_API BOOL scriptNativeAs(uint32_t threadId, uint64_t native, const uint64_t* args, int argc, uint64_t* ret, int retc) {
    if (!onScriptThread() || argc < 0 || argc > 32 || (argc && !args) || retc < 0 || retc > 4 || (retc && !ret)) return FALSE;
    const uint64_t thread = scriptThread(), w = wrapperOf(threadId);
    void* h = nativeHandler(native);
    if (!thread || !w || !h) return FALSE;
    uint64_t cells[32] = {}, out[4] = {};
    if (argc) memcpy(cells, args, sizeof(uint64_t) * argc);
    NativeContext c{cells, out, argc, 4};
    const uint64_t own = q64(thread + 8);
    *reinterpret_cast<uint64_t*>(thread + 8) = w;  // the natives read "this thread" through it
    const DWORD x = runHandler(h, &c);
    *reinterpret_cast<uint64_t*>(thread + 8) = own;
    if (x) return vhLog("scriptNativeAs: native %016llX as thread %u faulted 0x%08lX", static_cast<unsigned long long>(native), threadId, x), FALSE;
    if (retc) memcpy(ret, out, sizeof(uint64_t) * retc);
    return TRUE;
}
