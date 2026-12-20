// Runtime textures: a texture's bytes swapped where the game reads them.
//
// The game reads its texture stores (data\ttdb\...\*.ttpf) through the console's DirectStorage (XCRDAPI.dll): a
// factory from DStorageGetFactory, and queues whose EnqueueRequest the game calls through the queue's table. Every
// runner serves that API, so a hook on EnqueueRequest is the same on each. A read whose file offset, stored size and
// size match a swap, from the store file it names, is handed on as a read of the swap's bytes from memory. Its destination is left alone, so the
// runner lands, detiles and uploads our bytes as it would the file's. Under larp the texture's bytes live on the card
// only, so a texture changes only where it is read: a swap shows from the next time the game streams that texture in.
// Checked live under larp, 1.0.2.1, 2026-12-19 (docs/research/runtime-textures.md).
#include <windows.h>

#include <intrin.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <cstdio>
#include <vector>

#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "MinHook.h"
#include "core.h"

namespace {
// The game's read request (larp-hle modules/dstorage.rs Request, from the game's call sites; checked live).
struct Request {
    uint64_t options;
    void* destination;
    uint64_t pageOffset;
    uint32_t destinationSize;
    const void* source;
    uint64_t offset;
    uint32_t sourceSize;
    uint32_t intermediateSize;
    uint64_t tag;
    const char* name;
};
constexpr uint64_t kPageDestination = 1ull << 21, kMemorySource = 1ull << 22;
using EnqueueFn = void(__stdcall*)(void*, const Request*);
using OpenFn = HRESULT(__stdcall*)(void*, const wchar_t*, const GUID*, void**);

struct Swap {
    int id;
    int group;  // textureReplace's id for all of a texture's pieces, else 0
    HMODULE owner;
    std::string store;  // the store file's name, lower case ("ttdb_vehicles.ttpf"); empty: any file
    uint64_t offset;
    uint32_t storedSize, size;
    std::shared_ptr<std::vector<uint8_t>> bytes;
    std::atomic<uint32_t> hits{0};
};

std::shared_mutex g_lock;
std::unordered_multimap<uint64_t, std::shared_ptr<Swap>> g_swaps;  // by file offset
std::atomic<int> g_count;
int g_nextId = 1;
// Bytes of removed swaps, kept a minute: a read already queued with them still copies from them.
std::deque<std::pair<std::chrono::steady_clock::time_point, std::shared_ptr<std::vector<uint8_t>>>> g_retired;
EnqueueFn g_enqueue;
OpenFn g_open;
// The runner's file objects by the path they were opened with (lower case), from the factory's OpenFile, hooked at the
// start. A file opened before that is unknown, and a swap then matches by offset and sizes alone.
std::shared_mutex g_filesLock;
std::unordered_map<const void*, std::string> g_files;
std::atomic<uint32_t> g_unknownFile;
std::mutex g_hookLock;
bool g_hookTried;
std::string g_hookSays = "not tried";

void retire(const std::shared_ptr<Swap>& s) {  // g_lock held for writing
    const auto now = std::chrono::steady_clock::now();
    g_retired.emplace_back(now, s->bytes);
    while (!g_retired.empty() && now - g_retired.front().first > std::chrono::seconds(60)) g_retired.pop_front();
}

// The request as handed on: the same, or a memory read of a swap's bytes.
const Request* swapped(const Request* r, Request* copy) {
    if (!r || !g_count.load(std::memory_order_relaxed) || (r->options & (kPageDestination | kMemorySource))) return r;
    std::shared_lock<std::shared_mutex> lock(g_lock);
    auto range = g_swaps.equal_range(r->offset);
    for (auto it = range.first; it != range.second; ++it) {
        Swap& s = *it->second;
        if (s.storedSize != r->sourceSize || s.size != r->destinationSize) continue;
        if (!s.store.empty()) {
            std::shared_lock<std::shared_mutex> files(g_filesLock);
            auto f = g_files.find(r->source);
            if (f == g_files.end()) g_unknownFile++;
            else if (f->second.size() < s.store.size() || f->second.compare(f->second.size() - s.store.size(), s.store.size(), s.store) ||
                     (f->second.size() > s.store.size() && f->second[f->second.size() - s.store.size() - 1] != '\\'))
                continue;  // the same piece of another store file
        }
        *copy = *r;
        copy->options = kMemorySource;
        copy->source = s.bytes->data();
        copy->offset = 0;
        copy->sourceSize = s.size;
        copy->intermediateSize = 0;
        if (s.hits.fetch_add(1) == 0) vhLog("textures: swap %d read in place of offset 0x%llx", s.id, s.offset);
        return copy;
    }
    return r;
}

HRESULT __stdcall hkOpen(void* factory, const wchar_t* path, const GUID* iid, void** out) {
    const HRESULT r = g_open(factory, path, iid, out);
    if (r >= 0 && out && *out && path) {
        std::string p;
        for (const wchar_t* c = path; *c; c++) p += static_cast<char>(*c == L'/' ? '\\' : *c < 128 ? tolower(*c) : '?');
        std::unique_lock<std::shared_mutex> lock(g_filesLock);
        g_files[*out] = p;
    }
    return r;
}

void __stdcall hkEnqueue(void* queue, const Request* r) {
    Request copy;
    g_enqueue(queue, swapped(r, &copy));  // the runner copies the request before it returns
}

// DStorageGetFactory, as the game imports it, from the slot its import names. larp points the import directory at the
// table's last (empty) entry once it has filled the slots, so the entries before it are walked back to first: each
// must name a DLL inside the image and have its slots in the image's IAT.
void* factoryGetter() {
    uint8_t* base = gameBase();
    if (!base) return nullptr;
    __try {
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const DWORD size = nt->OptionalHeader.SizeOfImage;
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        const auto& iat = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
        if (!dir.VirtualAddress) return nullptr;
        auto valid = [&](const IMAGE_IMPORT_DESCRIPTOR* d) {
            if (!d->Name || d->Name >= size || !d->FirstThunk) return false;
            if (iat.VirtualAddress && (d->FirstThunk < iat.VirtualAddress || d->FirstThunk >= iat.VirtualAddress + iat.Size)) return false;
            const char* n = reinterpret_cast<const char*>(base + d->Name);
            size_t len = strnlen(n, 64);
            return len > 4 && len < 64 && !_stricmp(n + len - 4, ".dll");
        };
        auto first = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
        for (int back = 0; back < 4096 && valid(first - 1); back++) first--;
        for (auto d = first; d->Name; d++) {
            if (_stricmp(reinterpret_cast<char*>(base + d->Name), "XCRDAPI.dll") != 0) continue;
            auto names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
            for (int i = 0; names[i].u1.AddressOfData; i++)
                if (!IMAGE_SNAP_BY_ORDINAL64(names[i].u1.Ordinal) && names[i].u1.AddressOfData < size &&
                    !strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData)->Name, "DStorageGetFactory"))
                    return *reinterpret_cast<void**>(base + d->FirstThunk + 8 * i);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return nullptr;
}

// The queue's EnqueueRequest: the factory makes a queue of ours to show its table, then it is closed. Null when the
// factory fails or faults (no C++ objects here: the fault guard needs none).
struct QueueDesc {
    uint64_t source;
    uint16_t capacity;
    int8_t priority;
    const char* name;
    uint64_t unknown;
};
void* enqueueOf(void* get) {
    static const GUID kFactory = {0x62959d11, 0xd45f, 0x4884, {0xa0, 0xa3, 0xf7, 0x86, 0x2e, 0xa2, 0x43, 0xae}};
    QueueDesc desc{0, 16, 0, "vicehook textures", 0};
    void* factory = nullptr;
    void* queue = nullptr;
    void* enqueue = nullptr;
    __try {
        if (reinterpret_cast<HRESULT(__stdcall*)(const GUID*, void**)>(get)(&kFactory, &factory) >= 0 && factory) {
            void** fv = *reinterpret_cast<void***>(factory);
            if (reinterpret_cast<HRESULT(__stdcall*)(void*, const QueueDesc*, const GUID*, void**)>(fv[10])(factory, &desc, &kFactory, &queue) >= 0 &&
                queue) {
                void** qv = *reinterpret_cast<void***>(queue);
                enqueue = qv[3];
                reinterpret_cast<void(__stdcall*)(void*)>(qv[8])(queue);   // close
                reinterpret_cast<ULONG(__stdcall*)(void*)>(qv[2])(queue);  // release
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return enqueue;
}

// The factory, as DStorageGetFactory gives it (a fault is none).
void* factoryOf(void* get) {
    static const GUID kFactory = {0x62959d11, 0xd45f, 0x4884, {0xa0, 0xa3, 0xf7, 0x86, 0x2e, 0xa2, 0x43, 0xae}};
    void* factory = nullptr;
    __try {
        if (reinterpret_cast<HRESULT(__stdcall*)(const GUID*, void**)>(get)(&kFactory, &factory) < 0) factory = nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        factory = nullptr;
    }
    return factory;
}

// The queue's EnqueueRequest hooked, once.
bool hookQueue() {
    std::lock_guard<std::mutex> lock(g_hookLock);
    if (g_hookTried) return g_enqueue != nullptr;
    g_hookTried = true;
    void* get = factoryGetter();
    if (!get) return g_hookSays = "the game's DStorageGetFactory import wasn't found", false;
    void* enqueue = enqueueOf(get);
    if (!enqueue) return g_hookSays = "the storage factory made no queue", false;
    if (MH_CreateHook(enqueue, reinterpret_cast<void*>(&hkEnqueue), reinterpret_cast<void**>(&g_enqueue)) != MH_OK ||
        MH_EnableHook(enqueue) != MH_OK)
        return g_enqueue = nullptr, g_hookSays = "EnqueueRequest couldn't be hooked", false;
    g_hookSays = "on";
    vhLog("textures: the storage queue's EnqueueRequest hooked at %p", enqueue);
    return true;
}

int add(HMODULE owner, const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes, int group = 0) {
    if (!bytes || !size || !storedSize) return 0;
    auto s = std::make_shared<Swap>();
    if (store) for (const char* c = store; *c; c++) s->store += static_cast<char>(*c == '/' ? '\\' : tolower(static_cast<unsigned char>(*c)));
    s->group = group, s->owner = owner, s->offset = offset, s->storedSize = storedSize, s->size = size;
    s->bytes = std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(bytes), static_cast<const uint8_t*>(bytes) + size);
    std::unique_lock<std::shared_mutex> lock(g_lock);
    s->id = g_nextId++;
    g_swaps.emplace(offset, s);
    g_count++;
    return s->id;
}
}  // namespace

// At ViceHook's start: the factory's OpenFile hooked, so later swaps know each file object's path.
void texturesStart() {
    void* get = factoryGetter();
    void* factory = get ? factoryOf(get) : nullptr;
    if (!factory) return vhLog("textures: no storage factory yet: swaps will match by offset and sizes alone");
    void* open = (*reinterpret_cast<void***>(factory))[4];
    if (MH_CreateHook(open, reinterpret_cast<void*>(&hkOpen), reinterpret_cast<void**>(&g_open)) != MH_OK || MH_EnableHook(open) != MH_OK)
        return vhLog("textures: the storage factory's OpenFile couldn't be hooked");
}

std::string texturesText() {
    std::shared_lock<std::shared_mutex> lock(g_lock);
    std::string s = "textures: the storage hook is " + g_hookSays + ", " + std::to_string(g_swaps.size()) + " swaps, " +
                    std::to_string(g_files.size()) + " files known, " + std::to_string(g_unknownFile.load()) + " reads from an unknown file";
    for (auto& [offset, w] : g_swaps)
        s += "\n  swap " + std::to_string(w->id) + ": " + (w->store.empty() ? "any file" : w->store) + " offset 0x" + [&] { char b[24]; snprintf(b, sizeof b, "%llx", offset); return std::string(b); }() +
             ", " + std::to_string(w->storedSize) + " stored, " + std::to_string(w->size) + " bytes, read " + std::to_string(w->hits.load()) + " times";
    return s;
}

void texturesDrop(HMODULE module) {
    std::unique_lock<std::shared_mutex> lock(g_lock);
    for (auto it = g_swaps.begin(); it != g_swaps.end();)
        if (it->second->owner == module) retire(it->second), it = g_swaps.erase(it), g_count--;
        else ++it;
}

void textureFileForTest(const void* object, const char* path) {
    std::unique_lock<std::shared_mutex> lock(g_filesLock);
    g_files[object] = path;
}

const void* textureSwapForTest(const void* request, void* copy) {
    return swapped(static_cast<const Request*>(request), static_cast<Request*>(copy));
}

int textureSwapAddFor(HMODULE owner, const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes) {
    return add(owner, store, offset, storedSize, size, bytes);
}

VH_API int textureSwapAdd(const char* store, uint64_t offset, uint32_t storedSize, uint32_t size, const void* bytes) {
    if (!hookQueue()) {
        vhLog("textures: no swap: %s", g_hookSays.c_str());
        return 0;
    }
    HMODULE owner = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(_ReturnAddress()), &owner);
    return add(owner, store, offset, storedSize, size, bytes);
}

VH_API BOOL textureSwapRemove(int id) {
    std::unique_lock<std::shared_mutex> lock(g_lock);
    BOOL found = FALSE;
    for (auto it = g_swaps.begin(); it != g_swaps.end();)
        if (id && (it->second->id == id || it->second->group == id)) retire(it->second), it = g_swaps.erase(it), g_count--, found = TRUE;
        else ++it;
    return found;
}

VH_API int textureSwapReads(int id) {
    std::shared_lock<std::shared_mutex> lock(g_lock);
    int n = -1;
    for (auto& [o, w] : g_swaps)
        if (id && (w->id == id || w->group == id)) n = (n < 0 ? 0 : n) + static_cast<int>(w->hits.load());
    return n;
}

// vicerpf's chunks.json (texture encode): each piece's file offset, stored size, size and the file holding its bytes.
std::vector<TextureChunk> textureChunksParse(const std::string& json) {
    std::vector<TextureChunk> out;
    auto number = [](const std::string& o, const char* name, uint64_t* v) {
        const size_t at = o.find(std::string("\"") + name + "\":");
        if (at == std::string::npos) return false;
        char* end = nullptr;
        *v = strtoull(o.c_str() + at + strlen(name) + 3, &end, 10);
        return end != o.c_str() + at + strlen(name) + 3;
    };
    const size_t list = json.find("\"chunks\"");
    for (size_t a = json.find('{', list == std::string::npos ? json.size() : list); a != std::string::npos; a = json.find('{', a + 1)) {
        const size_t b = json.find('}', a);
        if (b == std::string::npos) break;
        const std::string o = json.substr(a, b - a);
        TextureChunk c;
        uint64_t stored = 0, size = 0;
        const size_t f = o.find("\"file\":");
        const size_t q1 = f == std::string::npos ? f : o.find('"', f + 7), q2 = q1 == std::string::npos ? q1 : o.find('"', q1 + 1);
        if (!number(o, "offset", &c.offset) || !number(o, "stored", &stored) || !number(o, "size", &size) || q2 == std::string::npos) continue;
        c.stored = static_cast<uint32_t>(stored), c.size = static_cast<uint32_t>(size), c.file = o.substr(q1 + 1, q2 - q1 - 1);
        out.push_back(c);
        a = b;
    }
    return out;
}

// A texture of a store replaced by a PNG: vicerpf's texture encode makes each piece's bytes, and each becomes a swap.
VH_API int textureReplace(const char* store, uint64_t key, const char* png) {
    HMODULE owner = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(_ReturnAddress()), &owner);
    if (!store || !*store || !png || !*png) return 0;
    if (!hookQueue()) return vhLog("textures: no swap: %s", g_hookSays.c_str()), 0;
    auto wide = [](const char* u) {
        std::wstring w(MultiByteToWideChar(CP_UTF8, 0, u, -1, nullptr, 0), 0);
        MultiByteToWideChar(CP_UTF8, 0, u, -1, w.data(), static_cast<int>(w.size()));
        if (!w.empty()) w.pop_back();
        return w;
    };
    std::string said;
    std::wstring game;
    vicerpfRunNow({}, &said, &game);
    if (game.empty()) return vhLog("textures: textureReplace: the game folder wasn't found (ViceHook.ini [vicerpf] game=)"), 0;
    wchar_t temp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp)) return 0;
    static std::atomic<int> runs;
    const std::wstring out = std::wstring(temp) + L"ViceHook-texture-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++runs);
    wchar_t hex[24];
    swprintf_s(hex, L"%016llx", static_cast<unsigned long long>(key));
    std::wstring storePath = game + L"\\" + wide(store);
    for (auto& c : storePath) if (c == L'/') c = L'\\';
    const int code = vicerpfRunNow({L"texture", L"encode", L"--store", storePath, L"--key", hex, wide(png), L"-o", out}, &said, &game);
    if (code != 0) {
        vhLog("textures: textureReplace %s %ls: vicerpf texture encode exited with %d: %s", store, hex, code, said.c_str());
        return 0;
    }
    std::string json;
    if (FILE* f = _wfopen((out + L"\\chunks.json").c_str(), L"rb")) {
        char buf[4096];
        for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) json.append(buf, n);
        fclose(f);
    }
    const std::vector<TextureChunk> chunks = textureChunksParse(json);
    const char* name = strrchr(store, '/') ? strrchr(store, '/') + 1 : strrchr(store, '\\') ? strrchr(store, '\\') + 1 : store;
    int group = 0, made = 0;
    for (const TextureChunk& c : chunks) {
        std::vector<uint8_t> bytes(c.size);
        size_t got = 0;
        if (FILE* f = _wfopen((out + L"\\" + wide(c.file.c_str())).c_str(), L"rb")) got = fread(bytes.data(), 1, bytes.size(), f), fclose(f);
        if (got != bytes.size()) continue;
        const int id = add(owner, name, c.offset, c.stored, c.size, bytes.data(), group);
        if (!group) {
            group = id;
            std::unique_lock<std::shared_mutex> lock(g_lock);  // the first piece names the group too
            for (auto& [o, w] : g_swaps) if (w->id == id) w->group = id;
        }
        made++;
    }
    for (const TextureChunk& c : chunks) DeleteFileW((out + L"\\" + wide(c.file.c_str())).c_str());
    DeleteFileW((out + L"\\chunks.json").c_str());
    RemoveDirectoryW(out.c_str());
    if (made != static_cast<int>(chunks.size()) || !made) {
        vhLog("textures: textureReplace %s %ls: %d of %zu pieces read back", store, hex, made, chunks.size());
        if (group) textureSwapRemove(group);
        return 0;
    }
    vhLog("textures: textureReplace %s %ls from %s: %d pieces, id %d", store, hex, png, made, group);
    return group;
}
