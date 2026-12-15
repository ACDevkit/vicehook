// ViceMenu's saved settings (ViceMenu.ini), key names and spawn search, kept apart from menu.cpp so
// tests/settingstest.cpp can check them without the game.
#pragma once
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace vm {

// A small ini: [section] then key=value lines, ; or # comments. Unknown and malformed lines are counted in
// `bad` and skipped, so a damaged file never stops the menu: every value it lacks keeps its default.
struct Ini {
    struct Row { std::string section, key, value; };
    std::vector<Row> rows;
    int bad = 0;

    static std::string trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }

    static Ini parse(const std::string& text) {
        Ini ini;
        std::string section;
        size_t at = 0;
        while (at <= text.size()) {
            size_t nl = text.find('\n', at);
            std::string line = trim(text.substr(at, nl == std::string::npos ? std::string::npos : nl - at));
            at = nl == std::string::npos ? text.size() + 1 : nl + 1;
            if (line.empty() || line[0] == ';' || line[0] == '#') continue;
            if (line[0] == '[') {
                if (line.back() != ']' || line.size() < 3) { ini.bad++; section = "?"; continue; }
                section = trim(line.substr(1, line.size() - 2));
                continue;
            }
            size_t eq = line.find('=');
            if (eq == std::string::npos || eq == 0) { ini.bad++; continue; }
            ini.rows.push_back({section, trim(line.substr(0, eq)), trim(line.substr(eq + 1))});
        }
        return ini;
    }

    const std::string* get(const std::string& section, const std::string& key) const {
        const std::string* found = nullptr;  // the last one wins, as a hand edit appended below expects
        for (auto& r : rows)
            if (r.section == section && _stricmp(r.key.c_str(), key.c_str()) == 0) found = &r.value;
        return found;
    }

    void set(const std::string& section, const std::string& key, const std::string& value) {
        rows.push_back({section, key, value});
    }

    std::string text() const {
        std::string out, section = "\x01";
        for (auto& r : rows) {
            if (r.section != section) {
                section = r.section;
                out += (out.empty() ? "[" : "\n[") + section + "]\n";
            }
            out += r.key + "=" + r.value + "\n";
        }
        return out;
    }
};

// Whole decimal or 0x hex numbers only: "12abc" is not 12.
inline bool parseInt(const std::string& s, long long* out) {
    if (s.empty()) return false;
    char* end = nullptr;
    bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    long long v = static_cast<long long>(hex ? strtoull(s.c_str() + 2, &end, 16) : strtoll(s.c_str(), &end, 10));
    if (!end || *end || (hex && s.size() == 2)) return false;
    *out = v;
    return true;
}

inline bool parseU64(const std::string& s, uint64_t* out) {
    if (s.size() < 3 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return false;
    char* end = nullptr;
    uint64_t v = strtoull(s.c_str() + 2, &end, 16);
    if (!end || *end) return false;
    *out = v;
    return true;
}

// A choice index from the ini: the default unless the value is a whole number in [0, n).
inline int choiceOr(const std::string* v, int n, int def) {
    long long i;
    return v && parseInt(*v, &i) && i >= 0 && i < n ? static_cast<int>(i) : def;
}

inline bool boolOr(const std::string* v, bool def) {
    if (!v) return def;
    if (*v == "1" || _stricmp(v->c_str(), "true") == 0 || _stricmp(v->c_str(), "on") == 0) return true;
    if (*v == "0" || _stricmp(v->c_str(), "false") == 0 || _stricmp(v->c_str(), "off") == 0) return false;
    return def;
}

// Comma-separated 0x keys; anything else in the list is skipped.
inline std::vector<uint64_t> keyList(const std::string* v, size_t cap) {
    std::vector<uint64_t> out;
    if (!v) return out;
    size_t at = 0;
    while (at <= v->size() && out.size() < cap) {
        size_t c = v->find(',', at);
        uint64_t k;
        if (parseU64(Ini::trim(v->substr(at, c == std::string::npos ? std::string::npos : c - at)), &k)) out.push_back(k);
        if (c == std::string::npos) break;
        at = c + 1;
    }
    return out;
}

inline std::string hex64(uint64_t k) {
    char b[24];
    snprintf(b, sizeof(b), "0x%016llX", static_cast<unsigned long long>(k));
    return b;
}

// ---------------------------------------------------------------------------
// Key names for [keys]: F1..F24, NUMPAD0..NUMPAD9, A..Z, 0..9, the names below, or 0xNN.
// ---------------------------------------------------------------------------
struct KeyName { const char* name; int vk; };
inline const KeyName kKeyNames[] = {
    {"RETURN", VK_RETURN}, {"ENTER", VK_RETURN}, {"ESCAPE", VK_ESCAPE}, {"SPACE", VK_SPACE}, {"TAB", VK_TAB},
    {"BACK", VK_BACK}, {"INSERT", VK_INSERT}, {"DELETE", VK_DELETE}, {"HOME", VK_HOME}, {"END", VK_END},
    {"PRIOR", VK_PRIOR}, {"PAGEUP", VK_PRIOR}, {"NEXT", VK_NEXT}, {"PAGEDOWN", VK_NEXT}, {"UP", VK_UP},
    {"DOWN", VK_DOWN}, {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}, {"MULTIPLY", VK_MULTIPLY}, {"ADD", VK_ADD},
    {"SUBTRACT", VK_SUBTRACT}, {"DIVIDE", VK_DIVIDE}, {"DECIMAL", VK_DECIMAL},
};

inline int vkFromName(const std::string& raw) {
    std::string s;
    for (char c : raw) s += static_cast<char>(toupper(static_cast<unsigned char>(c)));
    if (s.size() == 1 && (isalnum(static_cast<unsigned char>(s[0])))) return s[0];  // 'A'..'Z', '0'..'9' are their VKs
    long long n = 0;
    if (s.size() > 1 && s[0] == 'F' && parseInt(s.substr(1), &n) && n >= 1 && n <= 24) return VK_F1 + static_cast<int>(n) - 1;
    if (s.size() == 7 && s.compare(0, 6, "NUMPAD") == 0 && isdigit(static_cast<unsigned char>(s[6]))) return VK_NUMPAD0 + (s[6] - '0');
    for (auto& k : kKeyNames)
        if (s == k.name) return k.vk;
    if (s.size() > 2 && s[0] == '0' && s[1] == 'X' && parseInt(raw, &n) && n > 0 && n < 255) return static_cast<int>(n);
    return 0;
}

inline std::string vkName(int vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "NUMPAD" + std::to_string(vk - VK_NUMPAD0);
    for (auto& k : kKeyNames)
        if (k.vk == vk) return k.name;
    char b[8];
    snprintf(b, sizeof(b), "0x%02X", vk);
    return b;
}

// For the screen: "Num 8" rather than NUMPAD8, "Num *" rather than MULTIPLY.
inline std::string vkLabel(int vk) {
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    switch (vk) {
        case VK_MULTIPLY: return "Num *";
        case VK_ADD: return "Num +";
        case VK_SUBTRACT: return "Num -";
        case VK_DIVIDE: return "Num /";
        case VK_DECIMAL: return "Num .";
        case VK_RETURN: return "Enter";
        case VK_ESCAPE: return "Esc";
        case VK_BACK: return "Backspace";
        case VK_UP: return "Up";
        case VK_DOWN: return "Down";
        case VK_LEFT: return "Left";
        case VK_RIGHT: return "Right";
        case VK_HOME: return "Home";
        case VK_END: return "End";
        case VK_DELETE: return "Delete";
        case VK_PRIOR: return "Page Up";
        case VK_NEXT: return "Page Down";
        case VK_SPACE: return "Space";
        case VK_TAB: return "Tab";
        default: return vkName(vk);
    }
}

// ---------------------------------------------------------------------------
// The menu's keys. Each has two keyboard keys: [keys] up=NUMPAD8 as before, and up2=UP, so the menu works without a
// numpad (arrows, Enter, Backspace). A missing line keeps its default, so a 0.6 ini reads as before.
// ---------------------------------------------------------------------------
enum MenuKey { K_NONE, K_OPEN, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_SELECT, K_BACK, K_FAV, K_HOTKEY, K_COUNT };
inline const char* const kKeyIni[K_COUNT] = {"", "open", "up", "down", "left", "right", "select", "back", "favourite", "hotkey"};
inline const char* const kKeyTitle[K_COUNT] = {"", "Open / close", "Up", "Down", "Left (change)", "Right (change)",
                                               "Select", "Back", "Favourite", "Set a hotkey"};
inline const int kKeyDefault[K_COUNT][2] = {
    {0, 0}, {VK_F4, 0}, {VK_NUMPAD8, VK_UP}, {VK_NUMPAD2, VK_DOWN}, {VK_NUMPAD4, VK_LEFT}, {VK_NUMPAD6, VK_RIGHT},
    {VK_NUMPAD5, VK_RETURN}, {VK_NUMPAD0, VK_BACK}, {VK_MULTIPLY, VK_END}, {VK_DIVIDE, VK_HOME}};

// A key a binding can take: not a mouse button, pad button, modifier or lock key, nor Esc (cancels), nor ViceHook's
// console and plugin reload keys (CONSOLE and RELOAD, as getHookKey gives them; 0 for none), which never reach the menu.
inline bool bindable(int vk, int console, int reload) {
    if (vk <= VK_XBUTTON2 || vk >= 0xFF || vk == VK_ESCAPE || vk == console || vk == reload) return false;
    if (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) return false;
    switch (vk) {
        case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LSHIFT: case VK_RSHIFT: case VK_LCONTROL:
        case VK_RCONTROL: case VK_LMENU: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_CAPITAL: case VK_NUMLOCK:
        case VK_SCROLL: case VK_PAUSE: case VK_SNAPSHOT: case VK_APPS:
            return false;
        default:
            return true;
    }
}

struct Hotkey { int vk; std::string id; };  // id: the menu item's English label

struct Bindings {
    int key[K_COUNT][2];
    std::vector<Hotkey> hot;
    int hookKey[2] = {VK_OEM_3, VK_INSERT};  // ViceHook's console and reload keys, as ViceMenu last read them

    Bindings() { reset(); }
    void reset() { memcpy(key, kKeyDefault, sizeof(key)); }
    // The menu keys back to the defaults; a hotkey on one of those keys is dropped.
    void resetKeys() {
        reset();
        hot.erase(std::remove_if(hot.begin(), hot.end(), [&](const Hotkey& h) { return menuKey(h.vk) != K_NONE; }), hot.end());
    }

    int menuKey(int vk) const {
        for (int k = K_OPEN; k < K_COUNT; k++)
            if (vk && (key[k][0] == vk || key[k][1] == vk)) return k;
        return K_NONE;
    }
    const Hotkey* hotkey(int vk) const {
        for (auto& h : hot)
            if (h.vk == vk) return &h;
        return nullptr;
    }
    const Hotkey* hotkeyFor(const std::string& id) const {
        for (auto& h : hot)
            if (h.id == id) return &h;
        return nullptr;
    }

    // Why VK can't be menu key K (its first or second key), or the hotkey of item ID (k == K_NONE): "" when it can.
    std::string conflict(int vk, int k, const std::string& id) const {
        if (!bindable(vk, hookKey[0], hookKey[1])) return "that key can't be bound";
        for (int o = K_OPEN; o < K_COUNT; o++)
            if (o != k && (key[o][0] == vk || key[o][1] == vk)) return std::string("already the menu key ") + kKeyTitle[o];
        for (auto& h : hot)
            if (h.vk == vk && (k != K_NONE || h.id != id)) return "already the hotkey of " + h.id;
        return "";
    }

    // Sets the hotkey of ID (vk 0 removes it); false, with WHY, when the key is taken.
    bool setHotkey(const std::string& id, int vk, std::string* why) {
        if (vk) {
            std::string c = conflict(vk, K_NONE, id);
            if (!c.empty()) { if (why) *why = c; return false; }
        }
        hot.erase(std::remove_if(hot.begin(), hot.end(), [&](const Hotkey& h) { return h.id == id; }), hot.end());
        if (vk) hot.push_back({vk, id});
        return true;
    }

    bool setMenuKey(int k, int slot, int vk, std::string* why) {
        if (vk || slot == 0) {  // the second key can be cleared; the first can't
            std::string c = conflict(vk, k, "");
            if (!c.empty()) { if (why) *why = c; return false; }
        }
        key[k][slot] = vk;
        return true;
    }

    // [keys] and [hotkeys] (F5=God mode: the key's name, then the item). BAD counts lines that were not used. A hotkey on
    // one of ViceHook's keys is kept: it does nothing while ViceHook has the key, and works again once a plugin moves
    // that key (only the Keys page refuses it). Dropped here, it would be gone from the file at the next save.
    void read(const Ini& ini, int* bad) {
        for (int k = K_OPEN; k < K_COUNT; k++)
            for (int s = 0; s < 2; s++) {
                const std::string* v = ini.get("keys", std::string(kKeyIni[k]) + (s ? "2" : ""));
                if (!v) continue;
                int vk = vkFromName(*v);
                if (s == 1 && (_stricmp(v->c_str(), "none") == 0 || v->empty())) vk = 0;
                else if (!vk) { (*bad)++; continue; }
                key[k][s] = vk;
            }
        hot.clear();
        const int hook[2] = {hookKey[0], hookKey[1]};
        hookKey[0] = hookKey[1] = 0;
        for (auto& r : ini.rows) {
            if (r.section != "hotkeys") continue;
            int vk = vkFromName(r.key);
            if (!vk || r.value.empty() || !setHotkey(r.value, vk, nullptr)) (*bad)++;
        }
        hookKey[0] = hook[0], hookKey[1] = hook[1];
    }
    void write(Ini& ini) const {
        for (int k = K_OPEN; k < K_COUNT; k++) {
            ini.set("keys", kKeyIni[k], vkName(key[k][0]));
            ini.set("keys", std::string(kKeyIni[k]) + "2", key[k][1] ? vkName(key[k][1]) : "none");
        }
        for (auto& h : hot) ini.set("hotkeys", vkName(h.vk), h.id);
    }
};

// Where a key goes. Menu open: its keys work the menu and are kept from the game, hotkeys wait. Menu closed: the game
// gets every key; the open key opens the menu, and a hotkey acts.
struct Route { int menuKey; const Hotkey* hot; bool keepFromGame; };
inline Route route(const Bindings& b, int vk, bool menuOpen) {
    int k = b.menuKey(vk);
    if (menuOpen) return {k, nullptr, k != K_NONE};
    if (k == K_OPEN) return {K_OPEN, nullptr, false};
    return {K_NONE, b.hotkey(vk), false};
}

// A numpad key is a menu key, and NumLock is off: the numpad then sends the arrows (and Num 0 Insert), so the menu
// says so.
inline bool numLockHint(const Bindings& b, bool numLockOn) {
    if (numLockOn) return false;
    for (int k = K_OPEN; k < K_COUNT; k++)
        for (int vk : b.key[k])
            if ((vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) || vk == VK_DECIMAL) return true;
    return false;
}

// [menu] checkUpdates: 1 yes, 0 no, -1 not answered (missing or unreadable): the menu asks once, and checks nothing
// until the answer is yes.
inline int updateAnswer(const std::string* v) {
    if (!v) return -1;
    bool a = boolOr(v, true), b = boolOr(v, false);
    return a == b ? (a ? 1 : 0) : -1;
}

// A line cut into rows of at most WIDTH characters, after a space, \ or ; where there is one; rows after the first are
// indented. For About's layer and log path, wider than the menu's panel.
inline std::vector<std::string> wrapRows(std::string line, size_t width) {
    std::vector<std::string> rows;
    for (bool first = true; !line.empty(); first = false) {
        size_t room = first ? width : width - 4, cut = line.size();
        if (cut > room) {
            cut = line.find_last_of(" \\;", room - 1);
            cut = cut == std::string::npos || cut < room / 4 ? room : cut + 1;
        }
        rows.push_back((first ? "" : "    ") + line.substr(0, cut));
        line.erase(0, cut);
        line.erase(0, std::min(line.size(), line.find_first_not_of(' ')));  // a row never starts with a space
    }
    return rows;
}
// Puts UTF-8 text on the clipboard as plain (Unicode) text: the About page's "Copy for bug report".
inline bool copyText(const std::string& utf8) {
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    HGLOBAL g = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, static_cast<size_t>(n) * sizeof(wchar_t)) : nullptr;
    if (!g) return false;
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, static_cast<wchar_t*>(GlobalLock(g)), n);
    GlobalUnlock(g);
    bool opened = OpenClipboard(nullptr) != FALSE;
    bool ok = opened && EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, g);
    if (opened) CloseClipboard();
    if (!ok) GlobalFree(g);  // the clipboard owns it once set
    return ok;
}
// ---------------------------------------------------------------------------
// Spawn search: every word of the query (split on spaces) is in the name, any case.
// ---------------------------------------------------------------------------
inline bool matchesQuery(const char* name, const std::string& query) {
    std::string n;
    for (const char* p = name; *p; p++) n += static_cast<char>(tolower(static_cast<unsigned char>(*p)));
    bool any = false;
    size_t at = 0;
    while (at < query.size()) {
        size_t sp = query.find(' ', at);
        std::string w = query.substr(at, sp == std::string::npos ? std::string::npos : sp - at);
        at = sp == std::string::npos ? query.size() : sp + 1;
        if (w.empty()) continue;
        for (auto& c : w) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        if (n.find(w) == std::string::npos) return false;
        any = true;
    }
    return any;
}

// The character a key types into the search field: model names are lower case, digits and underscores.
inline char searchChar(int vk) {
    if (vk >= 'A' && vk <= 'Z') return static_cast<char>(vk - 'A' + 'a');
    if (vk >= '0' && vk <= '9') return static_cast<char>(vk);
    if (vk == VK_OEM_MINUS) return '_';
    if (vk == VK_SPACE) return ' ';
    return 0;
}

// Only static catalogue names or keys become filenames. The same key can occur on several pages.
struct Preview {
    enum Kind { None, Vehicle, Prop, Weapon } kind = None;
    uint64_t key = 0;
    const char* model = nullptr;

    std::string stem() const {
        switch (kind) {
        case Vehicle: return std::string("VicePreviews\\vehicles\\") + model;
        case Prop: return std::string("VicePreviews\\props\\") + model;
        case Weapon: {
            char id[9];
            snprintf(id, sizeof(id), "%08x", static_cast<unsigned>(key));
            return std::string("VicePreviews\\weapons\\") + id;
        }
        default: return {};
        }
    }
};

// ViceHook owns registered textures for the session. Remember misses as well so a partial pack
// never causes repeated disk lookups while the cursor stays on one row.
class PreviewCache {
    std::map<std::pair<Preview::Kind, uint64_t>, int> ids;

public:
    template <typename Load> int texture(const Preview& p, Load load) {
        if (p.kind == Preview::None) return -1;
        auto [it, first] = ids.try_emplace(std::make_pair(p.kind, p.key), -1);
        if (first) {
            const std::string stem = p.stem();
            it->second = load(stem + ".webp");
            if (it->second < 0) it->second = load(stem + ".png");
        }
        return it->second;
    }
};

// ViceMenu.ini changed by something else (a mod manager, or by hand) while the game runs. Fed the file's last-write
// time at each look: true once a time not read yet has held for two looks in a row (a file still being written is
// left alone), and the caller reads it; changed() then says whether the text differs from what ViceMenu itself wrote
// or read last. The file as loaded at start is read once more that way, so an edit made while the game loaded counts.
struct FileWatch {
    uint64_t time = 0, seen = 0;  // the time read last; the time seen at the last look
    bool moved(uint64_t now) {
        if (now == time) return false;
        if (now != seen) {
            seen = now;
            return false;
        }
        time = now;
        return true;
    }
    void retry() { time = 0; }  // the read failed: the same time is read again at the next look
    static bool changed(const std::string& text, const std::string& lastSaved) {
        return !text.empty() && text != lastSaved;
    }
};

}  // namespace vm
