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

// "7 of 7 engine patterns resolved", or "5 of 7 engine patterns resolved; not found: young_space, old_space".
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
