// The part of ViceLua.asi (lua/vicelua.cpp) that needs no game: it starts the Lua host on the mods folder, stands
// aside while ViceMenu.asi is loaded, and drops what a mod asks of a menu. tests/luatest.cpp runs it with its
// stand-in game.
#pragma once
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../menu/luahost.h"
#include "../menu/settings.h"

namespace vl {

// ViceMenu.ini's [mods] off and [lua] memory_mb, when the player had ViceMenu before: what they switched off stays off.
inline void readMenuIni(lh::Host& h, const std::wstring& path) {
    std::string text;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && text.size() < (1u << 20);) text.append(b, n);
        fclose(f);
    }
    const vm::Ini ini = vm::Ini::parse(text);
    h.setOff(vm::splitNames(ini.get("mods", "off"), 64));
    long long mb = 0;
    if (const std::string* v = ini.get("lua", "memory_mb"); v && vm::parseInt(*v, &mb) && mb >= 8 && mb <= 1024)
        h.setMemoryCap(static_cast<size_t>(mb) << 20);
}

constexpr const char* kAside = "ViceMenu is loaded and runs the Lua mods; ViceLua stands aside";

struct Runner {
    lh::Game& game;
    std::wstring dir;                 // the mods folder, with a trailing backslash: scripts\ and ViceMenu.ini in it
    std::unique_ptr<lh::Host> host;   // null while ViceMenu runs the mods
    bool aside = false;
    std::vector<int> hot;             // keys down that a mod has bound, for the next frame

    // MENU: ViceMenu.asi is loaded. Asked once a second, so a plugin reload that adds or drops ViceMenu is seen.
    void check(bool menu) {
        if (menu && host) {
            host->close("shutdown");  // vh.on_unload first; their markers, phone tiles and sounds go too
            host.reset();
            hot.clear();
            game.log(kAside);
        } else if (menu && !aside) {
            game.log(kAside);
        } else if (!menu && !host) {
            host = std::make_unique<lh::Host>(game);
            readMenuIni(*host, dir + L"ViceMenu.ini");
            const int running = host->loadAll(dir + L"scripts");
            char line[64];
            snprintf(line, sizeof(line), "Lua mods: %d of %d running", running, static_cast<int>(host->mods().size()));
            game.log(line);
        }
        aside = menu;
    }
    // A key going down or up, as the keyboard handler gets it. No menu has the keys, so vh.on_key hears them all.
    void key(int vk, bool down) {
        if (!host || vk <= 0 || vk >= 256) return;
        host->key(vk, down, false);
        if (down && host->bound(vk)) hot.push_back(vk);
    }
    void frame() {
        if (!host) return;
        std::vector<int> keys;
        keys.swap(hot);
        for (int vk : keys) host->hotkey(vk);
        host->frame();
        // No menu shows pages, opens them or asks for a name: what a mod asks of one is dropped.
        size_t m, p;
        std::string title, text;
        host->takeDirty(), host->takeOpen(&m, &p), host->takeBack();
        if (host->takeAsk(&title, &text)) host->cancelAsk();
    }
};

}  // namespace vl
