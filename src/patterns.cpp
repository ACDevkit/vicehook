// Engine functions and globals ViceHook calls or reads that are not natives, found by byte pattern once the game
// image is found, so no address of one build is written into the code. A pattern must match exactly once in the
// image's executable sections: one that doesn't leaves its result empty, the log says why, and the features that
// need it turn themselves off. Every pattern below was taken from build 1.0.2.1 (Xbox Series, PE timestamp
// 1794606036); tests/selftest.cpp checks each against that exe: one match, at the address the code used before.
// "?" stands for a byte that differs between builds: a call target or a rip-relative displacement.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

// The newobj helper's young/old range check (1.0.2.1: newobj +0x40): mov rax, [young space]; mov [rsi], rbx;
// lea rcx, [rax + 0x1FFFFF]; cmp/setbe/cmp/setae/and; cmp cl, 1; jne; sub rsi, [old space]. Both heap globals
// come from this one match.
constexpr char kGcCheck[] =
    "48 8B 05 ? ? ? ? 48 89 1E 48 8D 88 FF FF 1F 00 48 39 D8 0F 96 C0 48 39 D9 0F 93 C1 20 C1 80 F9 01 75 ? 48 2B 35 ? ? ? ?";

struct Pattern {
    const char* name;
    const char* bytes;
    int disp;          // -1: the match is the result (a function); else the result is where the rip-relative disp32 at
                       // match + disp points (a global)
    const char* uses;  // the features that turn off without it
};
// Indexed by EnginePattern (core.h).
const Pattern kPatterns[P_COUNT] = {
    // pin: the engine's strong-handle helper void(holder, object), keeps a task object alive (docs/SPAWNING.md 2);
    // build 1.0.2.1 game+0x381A110. Starts push r15/r14/r12/rsi/rdi/rbx; sub rsp, 0x38; mov rdi, rdx; mov eax, [rip].
    {"pin", "41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ? ? ? ?", -1, "spawning, console pin"},
    // unpin: releases that handle, void(holder); build 1.0.2.1 game+0x205D410. Pushes; sub rsp, 0x28;
    // cmp dword [rcx], 0; mov rsi, rcx.
    {"unpin", "41 57 41 56 41 54 56 57 53 48 83 EC 28 83 39 00 48 89 CE", -1, "spawning, console unpin"},
    // script_call: runs a script VM function, (thread, &{u32 offset, u64 program}, argc, args, ret, retc); build
    // 1.0.2.1 game+0x3DE1F10. Pushes; sub rsp, 0x30; mov rax, [rcx+8]; mov rsi, rcx; mov rcx, gs:[0x58] (9 bytes,
    // wildcards: VIctory rewrites it in memory as a call to its TLS thunk and a nop, seen in game 2026-12-11);
    // mov rbx, r9; mov ebp, r8d; mov r14, rdx; mov r15d, [rax+0x348].
    {"script_call", "41 57 41 56 41 54 56 57 55 53 48 83 EC 30 48 8B 41 08 48 89 CE ? ? ? ? ? ? ? ? ? 4C 89 CB 44 89 C5 49 89 D6 44 8B B8 48 03 00 00", -1,
     "flow commands, story cash"},
    // newobj: the VM's object allocator, void(uint64_t* out, type record), which VM case 151 calls; build 1.0.2.1
    // game+0x7CD470. push rsi/rdi/rbx; sub rsp, 0x30; lea rbx, [rsp+0x28]; mov rsi, rcx; mov rdi, rdx; mov rcx, rdx;
    // lea r8, [rsp+0x20].
    {"newobj", "56 57 53 48 83 EC 30 48 8D 5C 24 28 48 89 CE 48 89 D7 48 89 D1 4C 8D 44 24 20", -1, "flow jump"},
    // young_space: the global pointing at the GC's 2 MB young space; build 1.0.2.1 game+0xABCE178 (kGcCheck +3).
    {"young_space", kGcCheck, 3, "flow commands, story cash"},
    // old_space: the global pointing at its 16 MB old space; build 1.0.2.1 game+0xABCE1E8 (kGcCheck +39).
    {"old_space", kGcCheck, 39, "flow commands, story cash"},
    // autosave_job: the global pointing at the free-roam autosave's job, read by the check the game makes before it
    // queues one (build 1.0.2.1 game+0x28BB4E0): cmp byte [blocked], 0; je; xor eax, eax; ret; mov rcx, [job]; mov al, 1;
    // cmp dword [rcx+8], 1 (1: queued or running); je; ret. The global is build 1.0.2.1 game+0x78B2680.
    {"autosave_job", "80 3D ? ? ? ? 00 74 03 31 C0 C3 48 8B 0D ? ? ? ? B0 01 83 79 08 01 74 EE C3", 15,
     "the save guard's check for an autosave being taken (Change model waits for it)"},
    // outfit_request: loads an outfit collection's look, bool(collection, owner, onLoaded, onFailed); build 1.0.2.1
    // game+0x27993D0. Pushes; sub rsp, 0x98; mov esi, ecx; lea rcx, [lock]; mov r14, r9; mov rdi, r8; mov ebx, edx;
    // call; mov ecx, esi; call (the record); test rax, rax; je; cmp byte [rax+0x7B], 1. Seen in VISE (MIT).
    {"outfit_request", "41 56 56 57 53 48 81 EC 98 00 00 00 89 CE 48 8D 0D ? ? ? ? 4D 89 CE 4C 89 C7 89 D3 E8 ? ? ? ? 89 F1 E8 ? ? ? ? 48 85 C0 74 ? 80 78 7B 01", -1,
     "outfitApply, spawnPedOutfit"},
    // pay_credit: the inventory's pay-in, (query, u32* transaction, item, i64 amount, reason, const u8* flags); its
    // first bytes send a positive amount on to the real function and else write "no transaction" and return: test r9,
    // r9; jg; mov eax, [no_transaction]; mov [rdx], eax; ret. Build 1.0.2.1 game+0x11FC930. Seen in VISE (MIT).
    {"pay_credit", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", -1, "moneyAdd"},
    // no_transaction: the id a transaction keeps when none was made, from the same bytes; build 1.0.2.1 game+0xAB3CD80.
    {"no_transaction", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", 11, "moneyAdd"},
    // local_inventory: the player's own inventory, CInventory*(); mov rax, [player]; test; je; mov ecx, [rax+0x9C];
    // jmp (by its id); xor eax, eax; ret; then the next function's first bytes, as one other function starts the same
    // way. Build 1.0.2.1 game+0x2EDE700.
    {"local_inventory", "48 8B 05 ? ? ? ? 48 85 C0 74 0B 8B 88 9C 00 00 00 E9 ? ? ? ? 31 C0 C3 CC CC CC CC CC CC 41 57 41 56 56 57 53 48 83 EC 20 0F B6 42 30", -1,
     "moneyAdd"},
    // pay_out: the inventory's pay-out, (transactions, u32* transaction, item, i64 amount, reason, const u8* flags), where
    // transactions+8 is pay_credit's query; it takes only five reasons (0x518E5C1C is the one the game passes when it
    // uses up an item). Pushes; sub rsp, 0x50; test r9, r9; je; mov ebp, [rsp+0xA0]; mov esi, r8d; mov rdi, rcx;
    // cmp ebp, imm. Build 1.0.2.1 game+0x11FC840.
    {"pay_out", "41 56 56 57 55 53 48 83 EC 50 4D 85 C9 0F 84 ? ? ? ? 8B AC 24 A0 00 00 00 44 89 C6 48 89 CF 81 FD", -1, "moneyAdd (taking)"},
    // ped_pool: the global pointing at the ped pool's header, read by what _GET_NUM_FREE_SLOTS_IN_PED_POOL counts:
    // sub rsp, 0x28; call (its capacity); mov rcx, [pool]; sub eax, [rcx+0x10] (used); ... Build 1.0.2.1
    // game+0xABB6918. The pools' layout was seen in VISE (MIT; docs/architecture/gta6-scarlett-ecs-reference.md).
    {"ped_pool", "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F", 12, "worldGetAll"},
    // vehicle_pool: a slot lookup in the vehicle pool: mov rcx, [pool]; mov rdi, r8; mov eax, edx; and eax, 0x1FFFF;
    // mov r8, [rcx+0x28] (the slots). Build 1.0.2.1 game+0xABBE8C8.
    {"vehicle_pool", "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B", 3, "worldGetAll"},
    // object_pool: the same lookup in the object pool: mov rax, [pool]; mov rcx, [rsp+0x20]; and ecx, 0x1FFFF;
    // mov rdx, [rax+0x28]. Build 1.0.2.1 game+0xABBE2E8.
    {"object_pool", "48 8B 05 ? ? ? ? 48 8B 4C 24 20 81 E1 FF FF 01 00 48 8B 50 28 8B", 3, "worldGetAll"},
    // entity_handle: the script handle of an entity, void(entity, out16, mode), mode 2 reads without registering.
    // Pushes; sub rsp, 0x38; vxorps; mov rsi, rdx; mov rdi, rcx; ...; cmp r8d, 2; je; cmp r8d, 1. Build 1.0.2.1
    // game+0x2A6520. Seen in VISE (MIT).
    {"entity_handle", "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E", -1,
     "worldGetAll"},
    // pickup_resolve: what DOES_PICKUP_EXIST asks, CPickup*(const handle16*): calls the registry's owner (+0x08), looks
    // the handle up in its list (+0x28), and takes an entry whose type (vtable +0x08) is 6. worldGetAll walks that list
    // with the same calls. Build 1.0.2.1 game+0x5897A00.
    {"pickup_resolve", "56 48 83 EC 30 48 89 CE E8 ? ? ? ? 48 85 C0 74 ? E8 ? ? ? ? C5 F8 10 06 48 8D 54 24 20 C5 F8 29 02 48 8B 48 20 E8 ? ? ? ? 48 85 C0 74 ? 48 89 C6 48 8B 00 48 89 F1 FF 50 08 66 83 F8 06", -1,
     "worldGetAll (pickups)"},
    // item_definition: an inventory bucket's definition by its pathset hash, const void*(u32): push rsi; mov rax,
    // [definitions]; test; je; movzx edx, word [rax+0xB8]; test; je; mov r8, [rax+0xB0]. Build 1.0.2.1 game+0x3338D40.
    {"item_definition", "56 48 8B 05 ? ? ? ? 48 85 C0 74 ? 0F B7 90 B8 00 00 00 48 85 D2 74 ? 4C 8B 80 B0 00 00 00", -1,
     "moneyAdd (stash and bank)"},
    // objective_set: in UILOG_SET_CACHED_OBJECTIVE's handler, where it writes its own hash and jumps on: mov rax, [rsi];
    // mov rcx, 0xBB8C275AF34A2E1E; mov [rax], rcx; jmp (the body, whose calls lead to the objective's manager, set_text
    // and print, and the UI lock). Build 1.0.2.1 game+0x44CD584. The chain was seen in VISE (MIT).
    {"objective_set", "48 8B 06 48 B9 1E 2E 4A F3 5A 27 8C BB 48 89 08 E9 ? ? ? ?", -1, "hudObjective"},
    // objective_clear: _CLEAR_CACHED_OBJECTIVE's handler, whose call at +0x1A leads to clear. Build 1.0.2.1
    // game+0x44BC7A0.
    {"objective_clear", "56 48 83 EC 20 83 79 10 00 78 ? 48 8D 35 ? ? ? ? 48 89 F1 E8 ? ? ? ? E8 ? ? ? ? 48 89 F1 48 83 C4 20 5E E9 ? ? ? ? 48 8B 01 48 B9 E8 2B 0F 20 07 BE 84 D8 48 89 08 EB", -1,
     "hudObjective"},
    // hint_builder: the game's builder of a hint message (HUD message type 7): pushes; sub rsp, 0x28; lea rax, [rcx+8];
    // lea rsi, [rsp+0x20]; mov [rsi], rax; mov rdi, [rcx]; call (the message manager); mov ecx, 0xF8 (its size); its calls
    // lead to the manager, allocate, the record's constructor (and so its vtables and set_string) and post. Build
    // 1.0.2.1 game+0x44F2520. Seen in VISE (MIT; core/src/hud_hint.cpp).
    {"hint_builder", "41 56 56 57 53 48 83 EC 28 48 8D 41 08 48 8D 74 24 20 48 89 06 48 8B 39 E8 ? ? ? ? B9 F8 00 00 00 48 89 C3", -1,
     "hudHint"},
    // subtitle_add: the subtitle renderer's add, u32(data, ms, const char* utf8) -> handle: pushes; sub rsp, 0x20; mov
    // r14, r8; mov ebp, edx; mov rsi, rcx; mov eax, -2; mov edi, 1; lock xadd [rsi+0xB8], edi (the handle counter).
    // Build 1.0.2.1 game+0x27F76F0. Seen in VISE (MIT; core/src/subtitle.cpp).
    {"subtitle_add", "41 56 56 57 55 53 48 83 EC 20 4D 89 C6 89 D5 48 89 CE B8 FE FF FF FF BF 01 00 00 00 F0 0F C1 BE B8 00 00 00", -1, "hudSubtitle"},
    // subtitle_remove: void(data, u32* handle): mov r8d, [rdx]; test; je; then the command ring's tail and head. Build
    // 1.0.2.1 game+0x27F7D40.
    {"subtitle_remove", "44 8B 02 45 85 C0 0F 84 ? ? ? ? 8B 81 C8 00 00 00 44 8B 89 C4 00 00 00", -1, "hudSubtitle"},
    // subtitle_data: the global pointing at the subtitle renderer's data, read by a thunk that passes it on: mov rcx,
    // [data]; jmp; then the next function's first bytes. Build 1.0.2.1 game+0xAB83DC8.
    {"subtitle_data", "48 8B 0D ? ? ? ? E9 ? ? ? ? CC CC CC CC 56 57 48 83 EC 38 4C", 3, "hudSubtitle"},
    // tip_ctor and toast_ctor: the constructors of HUD messages of type 4 (a tip) and 11 (a toast), 0x68 bytes each:
    // push rsi; sub rsp, 0x20; mov edx, TYPE; mov rsi, rcx; call (the base); its two vtables; +0x58 and +0x60 (its text)
    // zeroed. Build 1.0.2.1 game+0x237EA50 and game+0x5A7A130. Seen in VISE (MIT; core/src/game_ui.cpp).
    {"tip_ctor", "56 48 83 EC 20 BA 04 00 00 00 48 89 CE E8 ? ? ? ? 48 8D 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 89 06 48 89 4E 10 C7 46 58 00 00 00 00 48 C7 46 60 00 00 00 00 48 89 F0", -1, "hudNotice"},
    {"toast_ctor", "56 48 83 EC 20 BA 0B 00 00 00 48 89 CE E8 ? ? ? ? 48 8D 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 89 06 48 89 4E 10 C7 46 58 00 00 00 00 48 C7 46 60 00 00 00 00 48 89 F0", -1, "hudNotice"},
    // prompt_lookup: a prompt of the prompt manager by its handle, void*(int32): push rsi; sub rsp, 0x20; call; test rax,
    // rax; je; ... mov edx, 0x658AF017; ... call [r8+8]. Build 1.0.2.1 game+0x29E8D30. Seen in VISE (MIT).
    {"prompt_lookup", "56 48 83 EC 20 E8 ? ? ? ? 48 85 C0 74 1B 4C 8B 00 48 89 C1 BA 17 F0 8A 65 48 89 C6 41 FF 50 08", -1, "hudPrompt"},
    // prompt_set_text: a prompt's label as literal text, void(prompt, u32 label, const char* text): test rcx, rcx; je;
    // test r8, r8; jne; jmp; mov rdx, r8; jmp. Build 1.0.2.1 game+0x508D30.
    {"prompt_set_text", "48 85 C9 74 12 4D 85 C0 75 05 E9 ? ? ? ? 4C 89 C2 E9 ? ? ? ? C3", -1, "hudPrompt"},
    // blip_pool: the global pointing at the map markers' pool, read by a slot lookup: mov r14, [pool]; mov rdx,
    // [r14+0x28] (the slots' flags); mov ecx, ebx; mov rdi, [r14] (the entries); and ecx, 0xFFFFFF. Build 1.0.2.1
    // game+0x7BC6828. The pool's layout was seen in VISE (MIT; core/src/game_ui.cpp).
    {"blip_pool", "4C 8B 35 ? ? ? ? 49 8B 56 28 89 D9 49 8B 3E 81 E1 FF FF FF 00 8B", 3, "mapMarkerInfo"},
};

PatternResult g_found[P_COUNT];

bool readableRange(const uint8_t* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    for (const uint8_t* q = p; q < p + n; q = static_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize)
        if (!VirtualQuery(q, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
            return false;
    return true;
}

// Every match of BYTES in the executable sections of the image at BASE, at most 16.
std::vector<uint8_t*> matches(uint8_t* base, const char* bytes) {
    std::vector<int> pat;  // a byte, or -1 for "?"
    for (const char* s = bytes; *s;) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { pat.push_back(-1); s++; continue; }
        pat.push_back(static_cast<int>(strtoul(std::string(s, 2).c_str(), nullptr, 16)));
        s += 2;
    }
    // The longest run of fixed bytes is searched for; the rest is compared around it.
    size_t best = 0, bestLen = 0;
    for (size_t i = 0; i < pat.size();) {
        size_t j = i;
        while (j < pat.size() && pat[j] >= 0) j++;
        if (j - i > bestLen) best = i, bestLen = j - i;
        i = j == i ? i + 1 : j;
    }
    std::vector<uint8_t> anchor;
    for (size_t i = best; i < best + bestLen; i++) anchor.push_back(static_cast<uint8_t>(pat[i]));
    std::boyer_moore_horspool_searcher<std::vector<uint8_t>::iterator> find(anchor.begin(), anchor.end());

    std::vector<uint8_t*> out;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t *lo = base + sec->VirtualAddress, *hi = lo + sec->Misc.VirtualSize;
        if (!readableRange(lo, hi - lo)) {
            vhLog("patterns: section %.8s is not readable, not searched", reinterpret_cast<const char*>(sec->Name));
            continue;
        }
        for (uint8_t* p = lo; (p = std::search(p, hi, find)) != hi; p++) {
            uint8_t* m = p - best;
            if (m < lo || m + pat.size() > hi) continue;
            size_t k = 0;
            while (k < pat.size() && (pat[k] < 0 || m[k] == pat[k])) k++;
            if (k == pat.size()) out.push_back(m);
            if (out.size() == 16) return out;
        }
    }
    return out;
}

}  // namespace

void patternsResolve(uint8_t* base) {
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    uint8_t* end = base + nt->OptionalHeader.SizeOfImage;
    std::vector<uint8_t*> gc;  // kGcCheck's matches, searched once for both globals
    bool gcDone = false;
    for (int i = 0; i < P_COUNT; i++) {
        const Pattern& p = kPatterns[i];
        PatternResult& r = g_found[i];
        r = PatternResult{p.name, nullptr, 0};
        std::vector<uint8_t*> m;
        if (p.bytes == kGcCheck) {
            if (!gcDone) gc = matches(base, kGcCheck), gcDone = true;
            m = gc;
        } else {
            m = matches(base, p.bytes);
        }
        r.matches = static_cast<int>(m.size());
        if (m.size() == 1) {
            uint8_t* at = m[0];
            if (p.disp >= 0) {
                int32_t d;
                memcpy(&d, at + p.disp, 4);
                at = at + p.disp + 4 + d;
            }
            if (at >= base && at < end) r.at = at;
        }
        if (r.at)
            vhLog("pattern %s: game+0x%llX", p.name, static_cast<unsigned long long>(r.at - base));
        else
            vhLog("pattern %s: %s; off: %s", p.name,
                  r.matches == 1 ? "its target is outside the game image"
                  : r.matches   ? (std::to_string(r.matches) + (r.matches == 16 ? "+" : "") + " matches, not one").c_str()
                                : "not found",
                  p.uses);
    }
}

const PatternResult& pattern(EnginePattern p) { return g_found[p]; }

std::string patternNeed(std::initializer_list<EnginePattern> need) {
    std::string missing;
    for (EnginePattern p : need)
        if (!g_found[p].at) missing += std::string(missing.empty() ? "" : ", ") + kPatterns[p].name;
    return missing.empty() ? "" : "off: engine pattern " + missing + " not found in this game (see ViceHook.log)";
}

// "29 of 29 engine patterns resolved", or "27 of 29 engine patterns resolved; not found: young_space, old_space".
VH_API void* patternFind(const char* pattern, int* count) {
    if (count) *count = 0;
    uint8_t* base = gameBase();
    if (!pattern || !base) return nullptr;
    // Bytes as two hex digits, "?" or "??" for any byte, spaces between: checked here, as matches() trusts its input
    std::string norm;
    size_t fixed = 0;
    for (const char* s = pattern; *s;) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { norm += "? "; s += s[1] == '?' ? 2 : 1; continue; }
        if (!isxdigit(static_cast<unsigned char>(s[0])) || !isxdigit(static_cast<unsigned char>(s[1]))) return nullptr;
        norm += std::string(s, 2) + " ";
        s += 2;
        fixed++;
    }
    if (fixed < 4 || norm.size() > 3 * 256) return nullptr;  // at least 4 fixed bytes, at most 256 in all
    std::vector<uint8_t*> m = matches(base, norm.c_str());
    if (count) *count = static_cast<int>(m.size());
    return m.empty() ? nullptr : m.front();
}

VH_API int getPatterns(char* out, int cap) {
    int n = 0;
    std::string missing;
    for (int i = 0; i < P_COUNT; i++)
        if (g_found[i].at) n++;
        else missing += std::string(missing.empty() ? "" : ", ") + kPatterns[i].name;
    std::string s = std::to_string(n) + " of " + std::to_string(P_COUNT) + " engine patterns resolved";
    if (!missing.empty()) s += "; not found: " + missing;
    if (out && cap > 0) {
        size_t k = std::min<size_t>(s.size(), static_cast<size_t>(cap - 1));
        memcpy(out, s.data(), k);
        out[k] = 0;
    }
    return static_cast<int>(s.size());
}
