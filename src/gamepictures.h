#pragma once
#include "ttpf.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ViceMenu passes a game texture key through createTexture. The overlay
// thread finds the store, reads the requested bytes and decodes the art.
namespace gamepic {

struct Request {
    uint64_t key = 0;
    bool icon = false;
    bool raw = false;  // game-picture: the picture as it is, its own size and alpha
};
inline constexpr char prefix[] = "game-preview:";
// game-picture:NAME (a UI texture by its name, as the game names it) or game-picture:#KEY (its name64, 16 hex digits)
inline constexpr char picturePrefix[] = "game-picture:";
inline bool isRequest(const char* name) {
    return name && (!std::strncmp(name, prefix, sizeof(prefix) - 1) || !std::strncmp(name, picturePrefix, sizeof(picturePrefix) - 1));
}
inline bool parsePicture(const char* p, Request& r) {
    const size_t n = std::strlen(p);
    if (!n || n > 200) return false;
    for (size_t i = 0; i < n; ++i)
        if (static_cast<unsigned char>(p[i]) <= 0x20 || static_cast<unsigned char>(p[i]) >= 0x7F) return false;
    uint64_t key = 0;
    if (p[0] == '#') {
        if (n != 17) return false;
        for (int i = 1; i < 17; ++i) {
            const unsigned char c = p[i] | 0x20;
            if (c >= '0' && c <= '9') key = (key << 4) | (c - '0');
            else if (c >= 'a' && c <= 'f') key = (key << 4) | (c - 'a' + 10);
            else return false;
        }
    } else {
        key = ttpf::name64(p);
    }
    if (!key) return false;
    r = {key, false, true};
    return true;
}
inline bool parse(const char* name, Request& r) {
    if (name && !std::strncmp(name, picturePrefix, sizeof(picturePrefix) - 1)) return parsePicture(name + sizeof(picturePrefix) - 1, r);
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

// The arguments of a command line after the program, split as Windows splits them for the simple cases: spaces between,
// quotes around a path with spaces. Enough for paths, which is all storePath looks for.
inline std::vector<std::wstring> argsAfterProgram(const std::wstring& line) {
    std::vector<std::wstring> out;
    std::wstring cur;
    bool quoted = false, any = false;
    for (wchar_t c : line + L" ") {
        if (c == L'"') { quoted = !quoted, any = true; continue; }
        if ((c == L' ' || c == L'\t') && !quoted) {
            if (any) out.push_back(cur);
            cur.clear(), any = false;
            continue;
        }
        cur += c, any = true;
    }
    if (!out.empty()) out.erase(out.begin());  // the program itself
    return out;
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
    // larp run "<game folder>\game_scarlett_master.exe": the game is on the layer's own command line, wherever larp.exe is
    for (const std::wstring& a : argsAfterProgram(GetCommandLineW())) {
        if (a.find_first_of(L"\\/") == std::wstring::npos) continue;
        const DWORD attr = GetFileAttributesW(a.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) continue;
        const std::wstring dir = (attr & FILE_ATTRIBUTE_DIRECTORY) ? a : a.substr(0, a.find_last_of(L"\\/"));
        if (auto p = under(dir); !p.empty()) return p;
    }
    n = GetCurrentDirectoryW(4096, buf);
    return n && n < 4096 ? under(buf) : std::wstring{};
}

// Inventory art has straight alpha. Centre it without distortion on a
// dark, opaque 2:1 card. Vehicle pictures already fill the card.
inline bool decode(Request r, ttpf::Picture& pic, std::string& why) {
    if (r.raw) {  // as it is: halved while a side is over 2048, alpha premultiplied for the overlay
        if (!ttpf::decode(r.key, &pic, 1, &why)) return false;
        if (pic.width > 2048 || pic.height > 2048) {
            if (!ttpf::decode(r.key, &pic, pic.width > 4096 || pic.height > 4096 ? 4 : 2, &why)) return false;
        }
        if (pic.width <= 0 || pic.height <= 0 || pic.width > 2048 || pic.height > 2048) return why = "picture over 8192 pixels a side", false;
        for (auto& c : pic.bgra) {
            const uint32_t a = c >> 24;
            const auto mul = [&](int shift) { return (((c >> shift & 255) * a + 127) / 255) << shift; };
            c = (a << 24) | mul(0) | mul(8) | mul(16);
        }
        return true;
    }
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
