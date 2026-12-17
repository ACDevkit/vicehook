// ViceMenu's look: colours (a theme), where and how big the menu is (a layout), and drawing one page of it with
// ViceHook's overlay calls. menu.cpp draws with it; overlaytest renders each layout with it, without the game.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"

namespace vm {

struct Theme {
    uint32_t accent = 0xFF3E9AFF;   // the highlighted row and the header's line
    uint32_t onAccent = 0x0E1118FF; // text on the highlighted row
    uint32_t header = 0x1A1030F5;
    uint32_t panel = 0x0E1118E8;
    uint32_t text = 0xF2F2F7FF;
    uint32_t dim = 0x9AA0B4FF;
    uint32_t on = 0x2EE6D6FF;       // ON, and lines to act on now
    int font = 0;                   // drawTextFont's: 0 Segoe UI SemiBold ... 5 Georgia
    std::string banner;             // a picture for the header, beside ViceMenu.asi ("" for the word VICEMENU)
};

// The accent presets on Misc > Look: a theme with only the accent and header changed.
struct Preset { const char* name; uint32_t accent, header; };
inline const Preset kPresets[] = {
    {"Pink", 0xFF3E9AFF, 0x1A1030F5},  {"Orange", 0xFF8A3DFF, 0x2A1810F5}, {"Teal", 0x2EC4B6FF, 0x0F2224F5},
    {"Green", 0x5BD66BFF, 0x10221AF5}, {"Purple", 0xA77BFFFF, 0x1C1238F5}, {"Red", 0xFF4D4DFF, 0x2A1012F5},
};
constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

struct Layout {
    const char* name;
    float x, y, w, head, row, ts;  // fractions of the window: top left, width, header and row height, text size
    int rows;                      // rows shown before it scrolls
    bool sidebar;                  // full height at the left edge, with a darker band behind it
};
inline const Layout kLayouts[] = {
    {"Left", 0.025f, 0.10f, 0.21f, 0.060f, 0.032f, 0.019f, 14, false},
    {"Right", 0.765f, 0.10f, 0.21f, 0.060f, 0.032f, 0.019f, 14, false},
    {"Centre", 0.395f, 0.14f, 0.21f, 0.060f, 0.032f, 0.019f, 14, false},
    {"Compact", 0.020f, 0.08f, 0.17f, 0.045f, 0.025f, 0.015f, 20, false},
    {"Sidebar", 0.000f, 0.00f, 0.23f, 0.090f, 0.034f, 0.019f, 24, true},
};
constexpr int kLayoutCount = static_cast<int>(sizeof(kLayouts) / sizeof(kLayouts[0]));

// A theme file (ViceMenu.theme, or any .theme in a themes folder beside ViceMenu.asi): key = value lines. Colours are
// 0xRRGGBBAA or RRGGBB (opaque); layout is a layout's name or 1 to 5; font 0 to 5; banner a picture file's name. Lines
// it doesn't know and bad values are counted in BAD and skipped, the rest still read.
inline Theme readTheme(const std::string& text, int* layout = nullptr, int* bad = nullptr) {
    Theme t;
    int wrong = 0;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        auto trim = [](std::string s) {
            s.erase(0, s.find_first_not_of(" \t"));
            s.erase(s.find_last_not_of(" \t") + 1);
            return s;
        };
        if (eq == std::string::npos) { wrong++; continue; }
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        for (auto& c : k) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        auto colour = [&](uint32_t& out) {
            std::string h = v.rfind("0x", 0) == 0 || v.rfind("0X", 0) == 0 ? v.substr(2) : v.rfind('#', 0) == 0 ? v.substr(1) : v;
            char* stop = nullptr;
            unsigned long n = strtoul(h.c_str(), &stop, 16);
            if (h.empty() || *stop || (h.size() != 6 && h.size() != 8)) return void(wrong++);
            out = h.size() == 6 ? static_cast<uint32_t>(n) << 8 | 0xFF : static_cast<uint32_t>(n);
        };
        if (k == "accent") colour(t.accent);
        else if (k == "on_accent") colour(t.onAccent);
        else if (k == "header") colour(t.header);
        else if (k == "panel") colour(t.panel);
        else if (k == "text") colour(t.text);
        else if (k == "dim") colour(t.dim);
        else if (k == "on") colour(t.on);
        else if (k == "font") {
            char* stop = nullptr;
            long f = strtol(v.c_str(), &stop, 10);
            if (v.empty() || *stop || f < 0 || f > 5) wrong++;
            else t.font = static_cast<int>(f);
        } else if (k == "banner") {
            if (v.find_first_of("/\\:") != std::string::npos) wrong++;  // a file beside ViceMenu.asi, nothing else
            else t.banner = v;
        } else if (k == "layout") {
            int found = -1;
            for (int i = 0; i < kLayoutCount; i++) {
                std::string n = kLayouts[i].name, lv = v;
                for (auto& c : n) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                for (auto& c : lv) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
                if (n == lv || v == std::to_string(i + 1)) found = i;
            }
            if (found < 0) wrong++;
            else if (layout) *layout = found;
        } else {
            wrong++;
        }
    }
    if (bad) *bad = wrong;
    return t;
}

// One page as the menu shows it: the title, "3 / 12", the rows, and the notes and key hints under it.
struct MenuRow {
    std::string label, right, badge;    // badge: NEW or EXPERIMENTAL after the label, small, in the accent
    bool selected = false, on = false;  // on: the right text in the theme's ON colour
};
struct MenuView {
    std::string title, count;
    std::vector<MenuRow> rows;  // only the rows shown
    std::vector<std::string> help;  // the highlighted row's help, a line each
    std::vector<std::string> notes, hints;
};

// The width a text takes, as getTextWidth; overlaytest, which has no game window, sets its own measure.
inline float (*menuTextWidth)(const char*, float) = getTextWidth;

inline void menuText(const Theme& t, const char* s, float x, float y, float size, uint32_t rgba, int align) {
    if (t.font) drawTextFont(s, x, y, size, rgba, align, t.font);
    else drawText(s, x, y, size, rgba, align);
}

// Draws V with theme T in layout L; BANNER is a texture id for T.banner, or -1 for the word VICEMENU.
inline void drawMenu(const Theme& t, const Layout& l, int banner, const MenuView& v) {
    const float pad = 0.008f;
    if (l.sidebar) drawRect(0, 0, l.w, 1, t.panel);
    drawRect(l.x, l.y, l.w, l.head, t.header);
    drawRect(l.x, l.y + l.head - 0.004f, l.w, 0.004f, t.accent);
    if (banner >= 0) drawImage(banner, l.x, l.y, l.w, l.head - 0.004f, 1.f);
    else menuText(t, "VICEMENU", l.x + l.w / 2, l.y + l.head * 0.1f, l.head * 0.5f, t.accent, 1);
    float y = l.y + l.head;
    drawRect(l.x, y, l.w, l.row, 0x07080CF0);
    const float ty = (l.row - l.ts) * 0.4f;
    menuText(t, v.title.c_str(), l.x + pad, y + ty, l.ts, t.on, 0);
    menuText(t, v.count.c_str(), l.x + l.w - pad, y + ty, l.ts, t.dim, 2);
    y += l.row;
    if (!l.sidebar) drawRect(l.x, y, l.w, l.row * v.rows.size(), t.panel);
    for (const MenuRow& r : v.rows) {
        if (r.selected) drawRect(l.x, y, l.w, l.row, t.accent);
        menuText(t, r.label.c_str(), l.x + pad, y + ty, l.ts, r.selected ? t.onAccent : t.text, 0);
        if (!r.badge.empty())
            menuText(t, r.badge.c_str(), l.x + pad * 2 + menuTextWidth(r.label.c_str(), l.ts), y + ty + l.ts * 0.15f, l.ts * 0.6f,
                     r.selected ? t.onAccent : t.accent, 0);
        if (!r.right.empty())
            menuText(t, r.right.c_str(), l.x + l.w - pad, y + ty, l.ts, r.selected ? t.onAccent : r.on ? t.on : t.dim, 2);
        y += l.row;
    }
    const float line = l.ts * 1.05f;
    if (!v.help.empty()) {  // the highlighted row's help, in the text colour, over the key hints
        drawRect(l.x, y, l.w, 0.006f + line * v.help.size(), t.panel);
        for (size_t i = 0; i < v.help.size(); i++) menuText(t, v.help[i].c_str(), l.x + pad, y + 0.004f + line * i, l.ts * 0.74f, t.text, 0);
        y += 0.006f + line * v.help.size();
    }
    const size_t lines = v.notes.size() + v.hints.size();
    drawRect(l.x, y, l.w, 0.006f + line * lines, 0x07080CF0);
    for (size_t i = 0; i < lines; i++) {
        const bool note = i < v.notes.size();
        menuText(t, (note ? v.notes[i] : v.hints[i - v.notes.size()]).c_str(), l.x + l.w / 2, y + 0.004f + line * i,
                 l.ts * 0.74f, note ? t.on : t.dim, 1);
    }
}

}  // namespace vm
