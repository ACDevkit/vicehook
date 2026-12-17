// ViceMenu's Mods page: what it checks before it installs a zip, and the version answers it reads. Pure helpers, so
// tests/settingstest.cpp checks them without the game. The rules match installer/install.ps1's (docs/PACKAGE.md).
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace vm {

// A JSON object's string field KEY, or "" (a flat object such as vicemod.json; \" and \\ undone, other escapes kept).
inline std::string jsonField(const std::string& text, const std::string& key) {
    const std::string k = "\"" + key + "\"";
    for (size_t at = text.find(k); at != std::string::npos; at = text.find(k, at + 1)) {
        size_t p = at + k.size();
        while (p < text.size() && isspace(static_cast<unsigned char>(text[p]))) p++;
        if (p >= text.size() || text[p] != ':') continue;
        p++;
        while (p < text.size() && isspace(static_cast<unsigned char>(text[p]))) p++;
        if (p >= text.size() || text[p] != '"') return "";
        std::string out;
        for (p++; p < text.size() && text[p] != '"'; p++) {
            if (text[p] == '\\' && p + 1 < text.size() && (text[p + 1] == '"' || text[p + 1] == '\\')) p++;
            out += text[p];
        }
        return out;
    }
    return "";
}

// The first a.b.c in S ("v1.2.0", "garage-1.2.0") as 0xAABBCC, or 0 when there is none.
inline uint32_t versionIn(const std::string& s) {
    for (size_t i = 0; i < s.size(); i++) {
        unsigned a, b, c;
        int used = 0;
        if (isdigit(static_cast<unsigned char>(s[i])) && (i == 0 || !isdigit(static_cast<unsigned char>(s[i - 1]))) &&
            sscanf_s(s.c_str() + i, "%u.%u.%u%n", &a, &b, &c, &used) == 3 && a < 256 && b < 256 && c < 256)
            return (a << 16) | (b << 8) | c;
    }
    return 0;
}

inline bool plainId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id)
        if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
    return true;
}

// What a zip would put in the mods folder, from its entry names (as tar -tf lists them, '/' between parts; folders end
// in '/') and, for a mod package, its vicemod.json. OK false with WHY when ViceMenu won't install it.
struct ZipPlan {
    bool ok = false;
    std::string why, id, name, version;
    bool package = false, scripts = false, data = false;
    std::vector<std::string> asi;  // file names under asi/
};

inline ZipPlan planZip(const std::vector<std::string>& entries, const std::string& vicemodJson) {
    ZipPlan p;
    std::vector<std::string> names;
    for (auto& e : entries) {
        if (e.empty() || e.back() == '/') continue;  // a folder
        if (e[0] == '/' || e.find('\\') != std::string::npos || e.find(':') != std::string::npos) {
            p.why = "an entry with an unsafe path: " + e;
            return p;
        }
        for (size_t a = 0; a <= e.size();) {  // no "..", "." or empty part
            size_t b = e.find('/', a);
            const std::string part = e.substr(a, b == std::string::npos ? std::string::npos : b - a);
            if (part.empty() || part == "." || part == "..") {
                p.why = "an entry with an unsafe path: " + e;
                return p;
            }
            a = b == std::string::npos ? e.size() + 1 : b + 1;
        }
        names.push_back(e);
    }
    auto has = [&](const std::string& n) { return std::find(names.begin(), names.end(), n) != names.end(); };
    if (has("vicemod.json")) {
        p.package = true;
        p.id = jsonField(vicemodJson, "id"), p.name = jsonField(vicemodJson, "name"), p.version = jsonField(vicemodJson, "version");
        if (!plainId(p.id) || p.name.empty() || p.version.empty()) {
            p.why = "vicemod.json needs an id (letters, digits, - and _), a name and a version";
            return p;
        }
        const std::string sp = "scripts/" + p.id + "/";
        for (auto& n : names) {
            if (n == "vicemod.json") continue;
            if (n.rfind("asi/", 0) == 0 && n.find('/', 4) == std::string::npos) {
                const std::string f = n.substr(4);
                for (const char* never : {"ViceHook.dll", "ViceMenu.asi", "xinput1_4.dll", "vicerpf_mods.dll"})
                    if (_stricmp(f.c_str(), never) == 0) {
                        p.why = f + " comes from its own release, never in a package";
                        return p;
                    }
                p.asi.push_back(f);
            } else if (n.rfind(sp, 0) == 0) {
                p.scripts = true;
            } else if (n.rfind("data/", 0) == 0) {
                p.data = true;
            } else {
                p.why = n + " is outside asi/, " + sp + " and data/";
                return p;
            }
        }
        if (p.scripts && !has(sp + "main.lua")) return p.why = sp + " has no main.lua", p;
        if (!p.scripts && p.asi.empty() && !p.data) return p.why = "the package has nothing in asi/, " + sp + " or data/", p;
    } else {
        for (auto& n : names) {
            const size_t slash = n.find('/', 8);
            const std::string id = n.rfind("scripts/", 0) == 0 && slash != std::string::npos ? n.substr(8, slash - 8) : "";
            if (!plainId(id) || (!p.id.empty() && id != p.id)) {
                p.why = "not a Lua mod zip (every file under scripts/<id>/) nor a mod package (vicemod.json on top)";
                return p;
            }
            p.id = id;
        }
        if (p.id.empty() || !has("scripts/" + p.id + "/main.lua")) {
            p.why = "not a Lua mod zip (scripts/<id>/main.lua) nor a mod package (vicemod.json on top)";
            return p;
        }
        p.scripts = true;
        p.name = p.id;
    }
    p.ok = true;
    return p;
}

}  // namespace vm
