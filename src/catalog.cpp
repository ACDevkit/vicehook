// catalogGet: the game's catalogues as JSON, with keys that stay the same across runs and builds (docs/PLUGINS.md).
// vicerpf (0.7.0 or newer) reads them from the player's own game files once per game build, with `vicerpf catalog
// export`, into %LOCALAPPDATA%\ViceHook\cache\catalog\<build>; ViceHook keeps them in memory from then on. Each name is
// read from the game's own text, in the language the game shows, when the entry has a text label; vicerpf's name
// (English) stays when the game has no text for it, and parts have none.
// For parts and paints vicerpf also gives the models whose vehicle metadata names each one, and a wheel step's values;
// vehicleModFits and vehiclePartValue (src/vehparts.cpp) read those through catalogPartFits and catalogPartValue.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"
#include "gamepictures.h"
#include "minijson.h"
#include "ttpf.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
const char* const kKinds[] = {"weapon", "vehicle", "ped", "clothing", "kit", "part", "paint", "shopitem"};

struct Entry {
    std::string key, id, label, name, slot;
    bool hasModels = false;                         // vicerpf before part models (0.7.0) leaves them out
    std::vector<uint64_t> models;                   // name64 of each model whose metadata names it; none: a common part
    std::vector<std::pair<uint32_t, float>> values; // a wheel step's values, by field hash
};
std::mutex g_lock;
int g_state;  // 0 not asked, 1 making, 2 ready, -1 failed
std::string g_error;
std::map<std::string, std::vector<Entry>> g_kinds;
std::unordered_map<uint32_t, const Entry*> g_parts;  // parts and paints by id, into g_kinds
bool g_partsOld;                                     // the part files have no models

bool knownKind(const char* k) {
    for (const char* x : kKinds)
        if (k && !strcmp(k, x)) return true;
    return false;
}

bool readText(const std::wstring& path, std::string* out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    out->clear();
    char buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) out->append(buf, n);
    fclose(f);
    return !out->empty();
}

// One kind's file: a JSON array of {"kind","key","id","label","name"[,"slot"]}. False when it isn't one.
// A step's member as vicerpf names it: 8 hex digits of its hash, or its name when it knows one ("width"), which is the name's joaat
uint32_t fieldHash(const std::string& k) {
    bool hex = !k.empty() && k.size() <= 8;
    for (char c : k) hex = hex && isxdigit(static_cast<unsigned char>(c));
    if (hex) return static_cast<uint32_t>(strtoul(k.c_str(), nullptr, 16));
    uint32_t h = 0;
    for (char c : k) {
        h += static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

bool parseKind(const std::string& text, std::vector<Entry>* out) {
    minijson::Json j;
    if (!minijson::Parser(text.data(), text.size()).value(j) || j.kind != minijson::Json::Arr) return false;
    out->clear();
    for (auto& o : j.arr) {
        if (o.kind != minijson::Json::Obj || o["key"].kind != minijson::Json::Str) return false;
        Entry e{o["key"].str, o["id"].str, o["label"].str, o["name"].str, o["slot"].str};
        const minijson::Json& m = o["models"];
        e.hasModels = m.kind == minijson::Json::Arr;
        for (auto& x : m.arr)
            if (x.kind == minijson::Json::Str) e.models.push_back(ttpf::name64(x.str));
        for (auto& [k, x] : o["values"].obj)
            if (x.kind == minijson::Json::Num) e.values.push_back({fieldHash(k), static_cast<float>(x.num)});
        out->push_back(std::move(e));
    }
    return true;
}

bool partsOld(std::map<std::string, std::vector<Entry>>& kinds) {
    auto& p = kinds["part"];
    return !p.empty() && !p.front().hasModels;
}

void make() {
    auto fail = [](const std::string& why) {
        vhLog("catalogGet: %s", why.c_str());
        std::lock_guard<std::mutex> g(g_lock);
        g_error = why, g_state = -1;
    };
    std::wstring dir = gamepic::env(L"LOCALAPPDATA");
    dir = (dir.empty() ? vhDir() : dir + L"\\ViceHook") + L"\\cache\\catalog\\" + std::to_wstring(getGameVersion());
    for (size_t at = dir.find(L'\\', 3); at != std::wstring::npos; at = dir.find(L'\\', at + 1)) CreateDirectoryW(dir.substr(0, at).c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    std::map<std::string, std::vector<Entry>> kinds;
    auto loadAll = [&]() {
        for (const char* k : kKinds) {
            std::string text;
            std::vector<Entry> v;
            if (!readText(dir + L"\\" + std::wstring(k, k + strlen(k)) + L".json", &text) || !parseKind(text, &v)) return false;
            kinds[k] = std::move(v);
        }
        return true;
    };
    // vicerpf writes them all again; "" when it did, else why not
    auto exportAll = [&]() -> std::string {
        std::string out;
        std::wstring game;
        vicerpfRunNow({}, &out, &game);  // only finds the game
        if (game.empty()) return "the game's folder wasn't found (ViceHook.ini [vicerpf] game=)";
        const int code = vicerpfRunNow({L"catalog", L"export", game, L"-o", dir}, &out, &game);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (code == 0) return "";
        // an older vicerpf doesn't know the command at all
        const bool old = out.find("unrecognized subcommand") != std::string::npos || out.find("invalid value 'export'") != std::string::npos;
        return std::string("vicerpf couldn't write the catalogues") + (old ? " (it needs vicerpf 0.7.0 or newer)" : "") +
               (out.empty() ? std::string() : ": " + out.substr(out.size() > 300 ? out.size() - 300 : 0));
    };
    if (!loadAll()) {  // not made yet for this build (or a file broken)
        if (std::string why = exportAll(); !why.empty()) return fail(why);
        kinds.clear();
        if (!loadAll()) return fail("vicerpf's catalogue files didn't read");
    } else if (partsOld(kinds)) {  // made by a vicerpf from before part models: once more, keeping these if that fails
        auto keep = kinds;
        if (!exportAll().empty() || (kinds.clear(), !loadAll())) kinds = std::move(keep);
    }
    size_t total = 0;
    for (auto& [k, v] : kinds) total += v.size();
    const bool old = partsOld(kinds);
    vhLog("catalogGet: %zu entries in %zu kinds, from %ls%s", total, kinds.size(), dir.c_str(),
          old ? " (no part models in them: vehicleModFits needs vicerpf 0.7.0 or newer)" : "");
    std::lock_guard<std::mutex> g(g_lock);
    g_kinds = std::move(kinds), g_state = 2, g_partsOld = old;
    for (const char* k : {"part", "paint"})
        for (const Entry& e : g_kinds[k]) g_parts[static_cast<uint32_t>(strtoul(e.key.c_str(), nullptr, 16))] = &e;
}

// The entry for part ID once the catalogues are ready (the first call starts them); nullptr before, or when unknown.
const Entry* partEntry(uint32_t id) {
    std::lock_guard<std::mutex> g(g_lock);
    if (g_state == 0) {
        g_state = 1;
        std::thread(make).detach();
    }
    if (g_state != 2) return nullptr;
    auto it = g_parts.find(id);
    return it == g_parts.end() ? nullptr : it->second;
}

void esc(std::string& o, const std::string& s) {
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += static_cast<char>(c);
        else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else o += static_cast<char>(c);
    }
}
}  // namespace

// The JSON array of KIND's entries: its length in bytes (without the 0), written into OUT when CAP holds it and the 0;
// 0 while vicerpf makes the files (the first call starts it); -1 for an unknown kind or when making them failed
// (catalogGetError says why).
VH_API int catalogGet(const char* kind, char* out, int cap) {
    if (!knownKind(kind)) return -1;
    std::vector<Entry> v;
    {
        std::lock_guard<std::mutex> g(g_lock);
        if (g_state == 0) {
            g_state = 1;
            std::thread(make).detach();
        }
        if (g_state != 2) return g_state == -1 ? -1 : 0;
        v = g_kinds[kind];
    }
    std::string o = "[";
    char name[512];
    for (size_t i = 0; i < v.size(); i++) {
        const Entry& e = v[i];
        // the game's own text for the label, in its current language
        std::string nm = e.name;
        if (!e.label.empty() && strcmp(kind, "part") && strcmp(kind, "paint")) {
            const uint32_t label = static_cast<uint32_t>(strtoul(e.label.c_str(), nullptr, 16));
            if (label && textLabelGet(label, name, sizeof(name)) > 0) nm = name;
        }
        o += i ? ",{\"kind\":\"" : "{\"kind\":\"";
        o += kind;
        o += "\",\"key\":\"", esc(o, e.key), o += "\",\"id\":\"", esc(o, e.id), o += "\",\"label\":\"", esc(o, e.label);
        o += "\",\"name\":\"", esc(o, nm), o += "\"";
        if (!e.slot.empty()) o += ",\"slot\":\"", esc(o, e.slot), o += "\"";
        o += "}";
    }
    o += "]";
    if (o.size() > 0x7FFFFFF0) return -1;
    if (out && cap > static_cast<int>(o.size())) memcpy(out, o.c_str(), o.size() + 1);
    return static_cast<int>(o.size());
}

// 1 when part PART suits model MODEL (a 64-bit model key): that model's metadata names it, or no model's does (a common
// part); 0 when only other models name it; -1 when it can't tell (catalogues not ready, the part unknown, or no models in
// the files). The entries never change once ready, so they're read without the lock.
int catalogPartFits(uint64_t model, uint32_t part) {
    const Entry* e = partEntry(part);
    if (!e || !e->hasModels || !model) return -1;
    if (e->models.empty()) return 1;
    for (uint64_t m : e->models)
        if (m == model) return 1;
    return 0;
}

// A wheel step's value by its field hash, into OUT; false when the part has no such value (or isn't known yet).
bool catalogPartValue(uint32_t part, uint32_t field, float* out) {
    const Entry* e = partEntry(part);
    if (!e) return false;
    for (auto& [f, v] : e->values)
        if (f == field) {
            if (out) *out = v;
            return true;
        }
    return false;
}

VH_API int catalogGetError(char* out, int cap) {
    std::lock_guard<std::mutex> g(g_lock);
    if (g_state != -1 || !out || cap <= 0) return g_state == -1 ? static_cast<int>(g_error.size()) : 0;
    snprintf(out, cap, "%s", g_error.c_str());
    return static_cast<int>(g_error.size());
}
