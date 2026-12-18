#pragma once
#include "ttpf.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

// ViceMenu passes a game texture key through createTexture. The overlay
// thread finds the store, reads the requested bytes and decodes the art.
namespace gamepic {

struct Request {
    uint64_t key = 0;
    bool icon = false;
};
inline constexpr char prefix[] = "game-preview:";
inline bool parse(const char* name, Request& r) {
    if (!name || std::strncmp(name, prefix, sizeof(prefix) - 1)) return false;
    const char* p = name + sizeof(prefix) - 1;
    if ((*p != 'i' && *p != 'v') || p[1] != '/') return false;
    uint64_t key = 0;
    for (int i = 2; i < 18; ++i) {
        unsigned char c = p[i];
        if (c >= '0' && c <= '9') key = (key << 4) | (c - '0');
        else if (c >= 'a' && c <= 'f') key = (key << 4) | (c - 'a' + 10);
        else return false;
    }
    if (!key || p[18]) return false;
    r = {key, p[0] == 'i'};
    return true;
}

inline std::wstring env(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n || n > 32768) return {};
    std::wstring s(n, 0);
    const DWORD len = GetEnvironmentVariableW(name, s.data(), n);
    if (len >= n) return {};
    s.resize(len);
    return s;
}

// Vodka keeps the game in a separate directory. Read just the gameDir
// string from its local launcher settings. Never modify launcher settings.
inline std::wstring vodkaFolder() {
    const auto app = env(L"APPDATA");
    if (app.empty()) return {};
    FILE* f = nullptr;
    _wfopen_s(&f, (app + L"\\app.skuza.vodka\\launcher-config.json").c_str(), L"rb");
    if (!f) return {};
    std::string s(65536, 0);
    const size_t read = fread(s.data(), 1, s.size(), f);
    s.resize(read);
    fclose(f);
    auto pos = s.find("\"gameDir\"");
    if (pos == s.npos || (pos = s.find(':', pos + 9)) == s.npos) return {};
    pos = s.find_first_not_of(" \t\r\n",pos + 1);
    if (pos == s.npos || s[pos] != '"') return {};
    std::string path;
    for (++pos; pos < s.size() && s[pos] != '"'; ++pos) {
        if (s[pos] == '\\' && (++pos == s.size() || (s[pos] != '\\' && s[pos] != '/'))) return {};
        path += s[pos];
    }
    if (pos == s.size() || path.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), int(path.size()), nullptr, 0);
    if (!n) return {};
    std::wstring dir(n, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), int(path.size()), dir.data(), n);
    return dir;
}

inline std::wstring under(std::wstring dir) {
    for (int i = 0; i < 5 && !dir.empty(); ++i) {
        auto p = dir + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
        DWORD attr = GetFileAttributesW(p.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return p;
        auto at = dir.find_last_of(L"/\\");
        if (at == std::wstring::npos) break;
        dir.resize(at);
    }
    return {};
}

inline std::wstring storePath(const std::wstring& mods) {
    const auto overrideDir = env(L"VICEHOOK_GAME_DIR");
    if (!overrideDir.empty()) return under(overrideDir);
    if (auto p = under(mods); !p.empty()) return p;
    wchar_t buf[4096] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, 4096);
    if (n && n < 4096) {
        const std::wstring exe(buf, n);
        if (auto p = under(exe.substr(0, exe.find_last_of(L"/\\"))); !p.empty()) return p;
        if (exe.size() >= 9 && !_wcsicmp(exe.c_str() + exe.size() - 9, L"vodka.exe")) {
            if (auto p = under(vodkaFolder()); !p.empty()) return p;
        }
    }
    // VODKA's Linux launcher (linux/run.sh) has no launcher-config.json; it gives the game folder in LARP_GAME_DIR
    if (auto p = under(env(L"LARP_GAME_DIR")); !p.empty()) return p;
    n = GetCurrentDirectoryW(4096, buf);
    return n && n < 4096 ? under(buf) : std::wstring{};
}

// Inventory art has straight alpha. Centre it without distortion on a
// dark, opaque 2:1 card. Vehicle pictures already fill the card.
inline bool decode(Request r, ttpf::Picture& pic, std::string& why) {
    if (!ttpf::decode(r.key, &pic, 1, &why)) return false;
    if (pic.width <= 0 || pic.height <= 0 || pic.width > 512 || pic.height > 256) {
        why = "unexpected preview dimensions";
        return false;
    }
    if (!r.icon) {
        for (auto& pixel : pic.bgra) pixel |= 0xff000000u;
        return true;
    }
    const int w = 512, h = 256;
    std::vector<uint32_t> card(w*h, 0xff1b1c25u);
    const int left = (w - pic.width) / 2, top = (h - pic.height) / 2;
    for (int y = 0; y < pic.height; ++y) {
        for (int x = 0; x < pic.width; ++x) {
            const uint32_t c = pic.bgra[y*pic.width + x], a = c >> 24;
            auto& dst = card[(top + y)*w + left + x];
            const auto blend = [&](int shift) {
                const auto channel = ((c >> shift & 255) * a + (dst >> shift & 255) * (255-a) + 127) / 255;
                return channel << shift;
            };
            dst = 0xff000000u | blend(0) | blend(8) | blend(16);
        }
    }
    pic.width = w;
    pic.height = h;
    pic.bgra.swap(card);
    return true;
}

}  // namespace gamepic
