// Text labels at run time: a plugin sets the text the game shows for a label (its 32-bit hash), changes it while it
// shows, and clears it to give the game's own text back. One hook on the game's text lookup (text_lookup): for a
// label set here it returns an entry of ours, which hands the game our text the way the game's own entries do
// (slot 1 writes the text pointer to the record's +0x18; seen in game with the pause rows). The game keeps the text
// pointer while the label shows, so each label has two fixed buffers and a set writes the one not shown: nothing is
// moved or freed while the game may read it. textLabelGet reads through the game's own reader (text_of_label), so it
// gives what the game would show, ours or its own.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <MinHook.h>
#include <intrin.h>

#include <atomic>
#include <cstring>
#include <mutex>

namespace {

constexpr int kLabels = 256;
constexpr size_t kTextMax = 512;                       // bytes with the NUL, UTF-8
constexpr uint64_t kAnyTable = 0xFFFFFFFEA5B67FD4ull;  // the text table id the game takes as "any", for its found
constexpr uint64_t kAskAny = 0xFFFFFFFF00000000ull;    // what the game passes to ask any table (its exists check)

struct TextEntry {
    const void* const* vtable;
    std::atomic<const char*> text;
};
bool entryNo(const TextEntry*, int, void*) { return false; }
bool entryGet(const TextEntry* self, int, void* record) {
    *reinterpret_cast<const char**>(static_cast<uint8_t*>(record) + 0x18) = self->text.load();
    return true;
}
const void* const kEntryVtable[16] = {
    reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryGet), reinterpret_cast<const void*>(&entryNo),
    reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo),
    reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo),
    reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo),
    reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo), reinterpret_cast<const void*>(&entryNo),
    reinterpret_cast<const void*>(&entryNo)};

struct Label {
    std::atomic<uint32_t> hash{0};  // 0: free
    HMODULE owner = nullptr;        // null: ViceHook's own (the pause rows)
    TextEntry entry{kEntryVtable, nullptr};
    char text[2][kTextMax] = {};
    int shown = 0;
    std::atomic<uint32_t> asked{0};  // the game's lookups of it
};
Label g_labels[kLabels];
std::atomic<int> g_used{0};
std::mutex g_lock;

using LookupFn = void* (*)(uint64_t*, uint32_t, uint8_t, uint64_t*);
using TextOfFn = const char* (*)(uint64_t*, uint32_t, uint8_t);
LookupFn g_lookup;
std::atomic<bool> g_hooked{false};
ULONGLONG g_hookTried;
std::mutex g_hookLock;

Label* find(uint32_t hash) {
    for (Label& l : g_labels)
        if (l.hash.load(std::memory_order_acquire) == hash) return &l;
    return nullptr;
}

void* hkLookup(uint64_t* table, uint32_t hash, uint8_t exact, uint64_t* found) {
    if (hash && g_used.load(std::memory_order_relaxed)) {
        if (Label* l = find(hash)) {
            if (l->asked++ == 0) vhLog("text labels: the game asked for label %08X", hash);
            if (table) *table = kAnyTable;
            if (found) *found = kAnyTable;
            return &l->entry;
        }
    }
    return g_lookup(table, hash, exact, found);
}

bool ensureHook() {
    if (g_hooked) return true;
    std::lock_guard<std::mutex> lock(g_hookLock);
    if (g_hooked) return true;
    if (!patternNeed({P_TEXT_LOOKUP}).empty() || stoodDown()) return false;
    const ULONGLONG now = GetTickCount64();
    if (g_hookTried && now - g_hookTried < 5000) return false;  // MinHook may not run yet: tried again later
    g_hookTried = now;
    void* at = pattern(P_TEXT_LOOKUP).at;
    MH_STATUS s = MH_CreateHook(at, reinterpret_cast<void*>(&hkLookup), reinterpret_cast<void**>(&g_lookup));
    if (s == MH_OK && (s = MH_EnableHook(at)) != MH_OK) MH_RemoveHook(at);
    if (s != MH_OK) {
        vhLog("text labels: hooking text_lookup failed (%s)", MH_StatusToString(s));
        return false;
    }
    g_hooked = true;
    vhLog("text labels: ready");
    return true;
}

}  // namespace

bool textLabelSetFor(HMODULE owner, uint32_t hash, const char* text) {
    if (!hash || !text) return false;
    const size_t n = strlen(text);
    if (n >= kTextMax || !ensureHook()) return false;
    std::lock_guard<std::mutex> lock(g_lock);
    Label* l = find(hash);
    if (!l) {
        for (Label& f : g_labels)
            if (!f.hash.load()) {
                l = &f;
                break;
            }
        if (!l) return false;  // all 256 in use
        l->owner = owner;
        l->asked = 0;
        memcpy(l->text[0], text, n + 1);
        l->shown = 0;
        l->entry.text = l->text[0];
        l->hash.store(hash, std::memory_order_release);
        g_used++;
        return true;
    }
    // the game may be reading the shown buffer: write the other one, then show it
    const int next = l->shown ^ 1;
    memcpy(l->text[next], text, n + 1);
    l->entry.text = l->text[next];
    l->shown = next;
    l->owner = owner;
    return true;
}

void textLabelClearFor(uint32_t hash) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (Label* l = find(hash)) {
        l->hash.store(0, std::memory_order_release);  // the entry's text stays as it was for a reader still holding it
        g_used--;
    }
}

void textLabelsDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (Label& l : g_labels)
        if (l.hash.load() && l.owner == module) l.hash.store(0, std::memory_order_release), g_used--;
}

uint32_t textLabelAsked(uint32_t hash) {
    Label* l = find(hash);
    return l ? l->asked.load() : 0;
}

VH_API BOOL textLabelSet(uint32_t label, const char* text) {
    HMODULE owner = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(_ReturnAddress()), &owner);
    return textLabelSetFor(owner, label, text) ? TRUE : FALSE;
}

VH_API void textLabelClear(uint32_t label) { textLabelClearFor(label); }

namespace {
// The game's reader, guarded: a fault is an empty text, not a crash.
int textOf(void* fn, uint32_t label, char* out, int cap) {
    uint64_t table = kAskAny;
    __try {
        const char* text = reinterpret_cast<TextOfFn>(fn)(&table, label, 0);
        int n = 0;
        while (text && text[n] && n < cap - 1) out[n] = text[n], n++;
        out[n] = 0;
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = 0;
        return 0;
    }
}
}  // namespace

VH_API int textLabelGet(uint32_t label, char* out, int cap) {
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (!label || !patternNeed({P_TEXT_OF_LABEL}).empty() || stoodDown()) return 0;
    return textOf(pattern(P_TEXT_OF_LABEL).at, label, out, cap);
}
