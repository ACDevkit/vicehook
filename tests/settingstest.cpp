// ViceMenu's ini, key names and spawn search (menu/settings.h), without the game: build/Release/settingstest.exe
#include <cstdio>
#include <cstring>

#include "../menu/settings.h"
#include "../menu/places.h"
#include "../menu/weaponlist.h"

static int g_fail;
static void check(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_fail++;
}

int main() {
    using namespace vm;
    // A damaged file: bad lines are counted and skipped, good lines still read, the last duplicate wins.
    Ini ini = Ini::parse("; comment\r\n[menu]\r\ngod=1\r\nrunRate=9\r\nthis line is junk\r\n=nokey\r\n[keys\r\n"
                         "open=F5\r\n[menu]\r\ngod=0\r\nweather=3\r\n[spawn]\r\nfavourites=0x0000000000000001, junk,0xAB\r\n");
    check(ini.bad == 3, "three bad lines counted");
    check(boolOr(ini.get("menu", "god"), true) == false, "last duplicate wins");
    check(choiceOr(ini.get("menu", "runRate"), 5, 2) == 2, "out-of-range choice falls back to its default");
    check(choiceOr(ini.get("menu", "weather"), 11, 0) == 3, "in-range choice read");
    check(choiceOr(ini.get("menu", "missing"), 4, 1) == 1, "missing choice keeps its default");
    check(ini.get("?", "open") && *ini.get("?", "open") == "F5", "rows under a broken header go to section ?");
    auto keys = keyList(ini.get("spawn", "favourites"), 50);
    check(keys.size() == 2 && keys[0] == 1 && keys[1] == 0xAB, "key list skips junk");
    long long n;
    check(!parseInt("12abc", &n) && parseInt("0x1F", &n) && n == 31 && parseInt("-3", &n) && n == -3, "whole numbers only");

    // Written, then read back the same.
    Ini out;
    out.set("menu", "god", "1");
    out.set("menu", "look", "2");
    out.set("keys", "open", "F4");
    Ini back = Ini::parse(out.text());
    check(back.bad == 0 && back.rows.size() == 3 && *back.get("keys", "open") == "F4" && *back.get("menu", "look") == "2",
          "round trip");

    // Key names.
    check(vkFromName("F4") == VK_F4 && vkFromName("f24") == VK_F24 && vkFromName("F25") == 0, "F keys");
    check(vkFromName("numpad8") == VK_NUMPAD8 && vkFromName("NUMPAD") == 0, "numpad keys");
    check(vkFromName("x") == 'X' && vkFromName("7") == '7' && vkFromName("Return") == VK_RETURN, "letters, digits, names");
    check(vkFromName("0x6A") == VK_MULTIPLY && vkFromName("0x1FF") == 0 && vkFromName("banana") == 0, "hex and junk");
    bool round = true;
    for (int vk = 1; vk < 255; vk++)
        if (vkFromName(vkName(vk)) != vk) round = false, printf("  vk 0x%02X -> %s\n", vk, vkName(vk).c_str());
    check(round, "every key name reads back as its key");
    check(vkLabel(VK_NUMPAD5) == "Num 5" && vkLabel(VK_MULTIPLY) == "Num *" && vkLabel(VK_F4) == "F4", "screen labels");

    // 0.7: menu keys with a second key each, routing, hotkeys and their conflicts, the update answer.
    {
        Bindings b;
        check(b.key[K_OPEN][0] == VK_F4 && b.key[K_UP][0] == VK_NUMPAD8 && b.key[K_DOWN][0] == VK_NUMPAD2 &&
                  b.key[K_LEFT][0] == VK_NUMPAD4 && b.key[K_RIGHT][0] == VK_NUMPAD6 && b.key[K_SELECT][0] == VK_NUMPAD5 &&
                  b.key[K_BACK][0] == VK_NUMPAD0 && b.key[K_FAV][0] == VK_MULTIPLY,
              "default keys: the 0.6 numpad keys, unchanged");
        check(b.menuKey(VK_UP) == K_UP && b.menuKey(VK_DOWN) == K_DOWN && b.menuKey(VK_LEFT) == K_LEFT &&
                  b.menuKey(VK_RIGHT) == K_RIGHT && b.menuKey(VK_RETURN) == K_SELECT && b.menuKey(VK_BACK) == K_BACK,
              "arrows, Enter and Backspace are menu keys too");

        // A 0.6 ini: its [keys] read as written, the second keys keep their defaults, nothing is counted bad.
        Ini old = Ini::parse("[menu]\ngod=1\ncheckUpdates=0\n[keys]\nopen=F4\nup=NUMPAD8\ndown=NUMPAD2\nleft=NUMPAD4\n"
                             "right=NUMPAD6\nselect=NUMPAD5\nback=NUMPAD0\nfavourite=MULTIPLY\n");
        Bindings o;
        int bad = 0;
        o.read(old, &bad);
        check(bad == 0 && memcmp(o.key, kKeyDefault, sizeof(o.key)) == 0 && o.hot.empty(), "a 0.6 ini reads with no change");
        Ini laptop = Ini::parse("[keys]\nup=UP\ndown=DOWN\nselect=RETURN\nback=BACK\n");  // the 0.6 README's laptop advice
        Bindings l;
        l.read(laptop, &bad);
        check(bad == 0 && l.menuKey(VK_UP) == K_UP && l.menuKey(VK_RETURN) == K_SELECT && l.menuKey(VK_NUMPAD8) == K_NONE,
              "a 0.6 laptop ini still works");

        // Routing: menu open vs closed.
        Route r = route(b, VK_UP, true);
        check(r.menuKey == K_UP && r.keepFromGame && !r.hot, "open: Up moves the menu and is kept from the game");
        r = route(b, VK_RETURN, true);
        check(r.menuKey == K_SELECT && r.keepFromGame, "open: Enter selects and is kept from the game");
        r = route(b, VK_BACK, true);
        check(r.menuKey == K_BACK && r.keepFromGame, "open: Backspace goes back and is kept from the game");
        r = route(b, VK_NUMPAD8, true);
        check(r.menuKey == K_UP && r.keepFromGame, "open: Num 8 moves the menu and is kept from the game");
        r = route(b, 'W', true);
        check(r.menuKey == K_NONE && !r.keepFromGame, "open: other keys still reach the game");
        bool closedToGame = true;
        for (int vk : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK, VK_NUMPAD5}) {
            r = route(b, vk, false);
            closedToGame &= r.menuKey == K_NONE && !r.keepFromGame && !r.hot;
        }
        check(closedToGame, "closed: arrows, Enter, Backspace and the numpad go to the game");
        r = route(b, VK_F4, false);
        check(r.menuKey == K_OPEN && !r.keepFromGame, "closed: F4 opens the menu");

        // Hotkeys and their conflicts.
        std::string why;
        check(b.setHotkey("God mode", VK_F5, &why), "F5 for God mode");
        r = route(b, VK_F5, false);
        check(r.hot && r.hot->id == "God mode" && !r.keepFromGame, "closed: F5 runs God mode");
        r = route(b, VK_F5, true);
        check(!r.hot && r.menuKey == K_NONE, "open: hotkeys wait");
        check(!b.setHotkey("Repair and clean", VK_F5, &why) && why == "already the hotkey of God mode", "refused: another hotkey");
        check(!b.setHotkey("Repair and clean", VK_F4, &why) && why == "already the menu key Open / close", "refused: the open key");
        check(!b.setHotkey("Repair and clean", VK_RETURN, &why) && why == "already the menu key Select", "refused: Enter");
        check(!b.setHotkey("Repair and clean", VK_NUMPAD8, &why), "refused: Num 8");
        bool reserved = true;
        for (int vk : {VK_ESCAPE, VK_LBUTTON, VK_SHIFT, VK_INSERT, VK_OEM_3, VK_NUMLOCK, VK_GAMEPAD_A, 0})
            reserved &= !b.setHotkey("Repair and clean", vk ? vk : 0xFF, &why);
        check(reserved, "refused: Esc, mouse, Shift, Insert, `, NumLock, pad buttons");
        check(b.setHotkey("God mode", VK_F6, &why) && b.hot.size() == 1 && b.hot[0].vk == VK_F6, "a new key moves the hotkey");
        check(b.setHotkey("God mode", 0, &why) && b.hot.empty(), "key 0 removes it");
        check(b.setHotkey("Repair and clean", VK_F6, &why) && b.setHotkey("God mode", VK_F5, &why), "two hotkeys");
        check(!b.setMenuKey(K_UP, 1, VK_F6, &why) && why == "already the hotkey of Repair and clean", "refused: a menu key on a hotkey");
        check(!b.setMenuKey(K_UP, 1, VK_RETURN, &why) && why == "already the menu key Select", "refused: a menu key on another");
        check(b.setMenuKey(K_UP, 1, VK_NUMPAD8, &why), "a menu key's two keys may be the same");
        check(b.setMenuKey(K_UP, 1, 'I', &why) && b.menuKey('I') == K_UP && b.menuKey(VK_UP) == K_NONE, "second key changed");
        check(b.setMenuKey(K_LEFT, 1, 0, &why) && b.key[K_LEFT][1] == 0, "a second key can be cleared");
        check(!b.setMenuKey(K_LEFT, 0, 0, &why), "a first key can't");

        // Keys and hotkeys written, then read back the same.
        Ini w;
        b.write(w);
        Ini back2 = Ini::parse(w.text());
        Bindings c;
        bad = 0;
        c.read(back2, &bad);
        check(bad == 0 && memcmp(c.key, b.key, sizeof(c.key)) == 0 && c.hot.size() == 2 && c.hotkey(VK_F6) &&
                  c.hotkey(VK_F6)->id == "Repair and clean" && c.hotkey(VK_F5)->id == "God mode",
              "keys and hotkeys round trip");
        check(*back2.get("keys", "up2") == "I" && *back2.get("keys", "left2") == "none" && *back2.get("hotkeys", "F5") == "God mode",
              "written as up2=I, left2=none, F5=God mode");

        // Bad hotkey lines are skipped and counted: a taken key, a menu key, an unknown key, no item.
        Ini h = Ini::parse("[hotkeys]\nF5=God mode\nF5=Heal\nNUMPAD5=Heal\nBANANA=Heal\nF7=\nF8=Speed boost\n");
        Bindings d;
        bad = 0;
        d.read(h, &bad);
        check(bad == 4 && d.hot.size() == 2 && d.hotkey(VK_F5)->id == "God mode" && d.hotkey(VK_F8), "bad hotkey lines skipped");

        // ViceHook's console and reload keys, as ViceMenu reads them (getHookKey): ` and Insert unless moved.
        check(bindable(VK_INSERT, VK_OEM_3, VK_F7) && !bindable(VK_F7, VK_OEM_3, VK_F7) && !bindable(VK_OEM_3, VK_OEM_3, 0) &&
                  bindable(VK_OEM_3, 0, 0),
              "bindable: ViceHook's keys refused wherever they are; a key they left is free; 0 is no key");
        Bindings m;
        m.hookKey[1] = VK_F7;  // a plugin moved ViceHook's reload from Insert to F7
        check(!m.setHotkey("Heal", VK_F7, &why) && m.setHotkey("Heal", VK_INSERT, &why) && !m.setHotkey("Heal", VK_OEM_3, &why) &&
                  m.hotkey(VK_INSERT),
              "reload moved to F7: F7 refused, Insert free, ` still the console's");
        Bindings mr;
        mr.hookKey[1] = VK_F7;
        bad = 0;
        mr.read(Ini::parse("[hotkeys]\nINSERT=Heal\nF7=God mode\n"), &bad);
        check(bad == 0 && mr.hotkey(VK_INSERT) && mr.hotkey(VK_F7) && mr.hookKey[1] == VK_F7 &&
                  !mr.setHotkey("Repair and clean", VK_F7, &why) && why == "that key can't be bound",
              "reload moved to F7: the ini's F7 hotkey is kept (it waits for F7 to be free); the Keys page still refuses F7");

        // NumLock hint: only when NumLock is off and a numpad key is a menu key.
        Bindings noNum;
        for (int k = K_OPEN; k < K_COUNT; k++) noNum.key[k][0] = VK_F13 + k;
        check(numLockHint(Bindings(), false) && !numLockHint(Bindings(), true) && !numLockHint(noNum, false), "NumLock hint");

        // The update answer: missing or unreadable is "not answered" (ask once), and only yes checks.
        std::string one = "1", zero = "0", on = "on", junk = "maybe";
        check(updateAnswer(nullptr) == -1 && updateAnswer(&junk) == -1 && updateAnswer(&one) == 1 &&
                  updateAnswer(&on) == 1 && updateAnswer(&zero) == 0,
              "update answer: missing -1, yes 1, no 0");
        check(updateAnswer(old.get("menu", "checkUpdates")) == 0 && updateAnswer(laptop.get("menu", "checkUpdates")) == -1,
              "a 0.6 ini's checkUpdates=0 is an answer; none asks");
    }

    // About's long lines wrap to the panel: every row fits, nothing is lost, rows break after a space, \ or ;.
    {
        std::string layer = "Layer: VIctory (or a fork) (victory.exe; game image victory-image-b99f876b74d4a77f-p2f9ea84c.dll)";
        std::string log = "Log: C:\\Users\\e.aldrich\\AppData\\Local\\victory\\mods\\ViceHook.log";
        bool fits = true, whole = true;
        for (auto* l : {&layer, &log}) {
            auto rows = wrapRows(*l, 40);
            std::string joined;
            for (size_t i = 0; i < rows.size(); i++) {
                fits &= rows[i].size() <= 40;
                joined += i ? rows[i].substr(4) : rows[i];
                printf("  [%s]\n", rows[i].c_str());
            }
            std::string want = *l;  // the space a row starts without is the only thing dropped
            want.erase(std::remove(want.begin(), want.end(), ' '), want.end());
            joined.erase(std::remove(joined.begin(), joined.end(), ' '), joined.end());
            whole &= joined == want;
        }
        check(fits && whole, "About lines wrap to 40 characters, nothing lost");
        check(wrapRows("Natives bound: 6820", 40).size() == 1 && wrapRows("", 40).empty(), "short lines stay whole");
    }
    // Copy for bug report: the text reaches the clipboard as plain Unicode text, read back the way a paste reads it.
    // The clipboard's text before the test is put back after. With the desktop locked Windows refuses every program the
    // clipboard (OpenClipboard: access denied), so there is nothing to test: that is reported as a skip, not a pass.
    if (!OpenClipboard(nullptr)) {
        printf("skip Copy for bug report: Windows refuses the clipboard here (error %lu; a locked desktop does this)\n",
               GetLastError());
    } else {
        CloseClipboard();
        auto readClip = [](std::wstring* out) {
            if (!OpenClipboard(nullptr)) return false;
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            const wchar_t* p = h ? static_cast<const wchar_t*>(GlobalLock(h)) : nullptr;
            if (p) *out = p, GlobalUnlock(h);
            CloseClipboard();
            return p != nullptr;
        };
        std::wstring before, got;
        bool hadText = readClip(&before);
        std::string report = "ViceHook 0.7.0\r\nGame build: 1794606036 (Xbox Series 1.0.2.1)\r\n"
                             "Layer: larp (larp.exe; game image larp-image-1.dll)\r\nNatives bound: 6820\r\n"
                             "Log: H:\\GTA6\\Larp\\mods\\ViceHook.log\r\n";
        bool copied = copyText(report);
        bool read = readClip(&got);
        std::wstring want(report.begin(), report.end());  // ASCII: widened byte for byte
        check(copied && read && got == want, "Copy for bug report: the clipboard holds the text");
        if (hadText) {
            std::string b8(WideCharToMultiByte(CP_UTF8, 0, before.c_str(), -1, nullptr, 0, nullptr, nullptr), '\0');
            WideCharToMultiByte(CP_UTF8, 0, before.c_str(), -1, &b8[0], static_cast<int>(b8.size()), nullptr, nullptr);
            b8.resize(strlen(b8.c_str()));
            copyText(b8);
        }
    }

    // Search.
    check(matchesQuery("banshee", "BAN"), "substring, any case");
    check(matchesQuery("prop_am_gurney_01a", "gurney 01") && !matchesQuery("prop_am_gurney_01a", "gurney 02"),
          "every word must match");
    check(!matchesQuery("banshee", "") && !matchesQuery("banshee", "   "), "an empty query matches nothing");
    check(searchChar('A') == 'a' && searchChar('5') == '5' && searchChar(VK_OEM_MINUS) == '_' && searchChar(VK_F1) == 0,
          "typed characters");

    // 0.8: saved positions ([teleports]) and prop sets.
    {
        std::vector<Place> places = {{"Beach house", 1.5f, -2.25f, 3.125f, 90.f}, {"  two words ", -2950.f, -6374.39f, 3.63f, -45.5f}};
        Ini w;
        writePlaces(w, places);
        int bad = 0;
        std::vector<Place> got = readPlaces(Ini::parse(w.text()), &bad);
        check(bad == 0 && got.size() == 2 && got[0].name == "Beach house" && got[0].x == 1.5f && got[0].y == -2.25f &&
                  got[0].z == 3.125f && got[0].heading == 90.f && got[1].name == "two words" && got[1].heading == -45.5f,
              "positions: written and read back");
        bad = 0;
        got = readPlaces(Ini::parse("[teleports]\n1=1 2 3 0 Home\n2=1 2 nan 0 Bad\n3=1 2 3 0\n4=junk\n5=4 5 6 7 Shop = big\n"), &bad);
        check(bad == 3 && got.size() == 2 && got[1].name == "Shop = big" && got[1].heading == 7.f,
              "positions: bad rows skipped and counted, = in a name kept");
        bad = 0;
        got = readPlaces(Ini::parse("[positions]\np1=10.5 20 30\np3=1 2 3\np2=x\n"), &bad);
        check(bad == 1 && got.size() == 2 && got[0].name == "Position 1" && got[0].x == 10.5f && got[1].name == "Position 3",
              "positions: a 0.7 ini's p1..p3 read as Position 1..3");
        bad = 0;
        got = readPlaces(Ini::parse("[positions]\np1=1 2 3\n[teleports]\n1=4 5 6 0 Kept\n"), &bad);
        check(got.size() == 1 && got[0].name == "Kept", "positions: [teleports] wins over the old slots");
        std::vector<Place> many;
        for (int i = 0; i < 500; i++) many.push_back({"P" + std::to_string(i), float(i), 0, 0, 0});
        Ini m;
        writePlaces(m, many);
        bad = 0;
        check(readPlaces(Ini::parse(m.text()), &bad).size() == 500 && bad == 0, "positions: no fixed slot limit (500)");
        check(nextPlaceName({{"Position 1", 0, 0, 0, 0}, {"Position 3", 0, 0, 0, 0}}) == "Position 2", "positions: next free name");
        check(upgradeHotkeyId("Go to position 2") == "Go to Position 2" && upgradeHotkeyId("Save position 3") == "Save this position now" &&
                  upgradeHotkeyId("Go to position 4") == "Go to position 4" && upgradeHotkeyId("God mode") == "God mode",
              "positions: 0.7 hotkeys follow the slots");
        check(cleanName("  a\tb\r\n ") == "ab" && cleanName(std::string(60, 'x')).size() == kMaxName, "names cleaned and capped");
        std::string zh = std::string(14, 'x') + "\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD\xE4\xB8\xAD";
        check(cleanName(zh).size() == 14 + 24, "names are not cut inside a UTF-8 character");
        check(nameChar('A', false) == 'a' && nameChar('A', true) == 'A' && nameChar('7', false) == '7' && nameChar('7', true) == 0 &&
                  nameChar(VK_OEM_MINUS, false) == '-' && nameChar(VK_OEM_MINUS, true) == '_' && nameChar(VK_F1, false) == 0,
              "name keys");

        std::vector<PropRec> set = {{0x69A90EE1885248A2ull, -2950.f, -6374.394f, 3.631f, 0.f, 0.f, 90.f},
                                    {0x0000000000000001ull, 1.f, 2.f, 3.f, -10.5f, 45.25f, -180.f}};
        int pbad = 0;
        std::vector<PropRec> back2 = parsePropSet(propSetText(set), &pbad);
        check(pbad == 0 && back2.size() == 2 && back2[0].model == set[0].model && back2[0].x == -2950.f && back2[0].y == -6374.394f &&
                  back2[0].yaw == 90.f && back2[1].pitch == -10.5f && back2[1].roll == 45.25f && back2[1].yaw == -180.f,
              "props: written and read back");
        pbad = 0;
        back2 = parsePropSet("# c\r\n0x10 1 2 3 0 0 0\r\n\r\n0x0 1 2 3 0 0 0\n12 1 2 3 0 0 0\n0x11 1 2 3 0 0\n"
                             "0x12 1 2 3 0 0 0 extra\n0x13 1 2 inf 0 0 0\n0x14 -1 -2 -3 1 2 3",
                             &pbad);
        check(pbad == 5 && back2.size() == 2 && back2[0].model == 0x10 && back2[1].model == 0x14 && back2[1].z == -3.f,
              "props: bad lines skipped and counted, CRLF and no last newline read");
        check(setFileName(" My set_1 ") == "My set_1.txt" && setFileName("a/b\\c:d*?") == "abcd.txt" && setFileName("  ") == "",
              "props: set file names");
    }

    // ViceMenu.ini changed on disk.
    {
        FileWatch w;
        check(!w.moved(100) && w.moved(100), "watch: the file as loaded is read once it held for two looks");
        check(!w.moved(100), "watch: the same time is no change");
        check(!w.moved(200) && !w.moved(300) && w.moved(300) && !w.moved(300), "watch: a time still moving waits, then is read once");
        w.retry();
        check(w.moved(300), "watch: a failed read is tried again");
        check(FileWatch::changed("[menu]\ngod=1\n", "[menu]\ngod=0\n"), "watch: other text is read again");
        check(!FileWatch::changed("[menu]\ngod=0\n", "[menu]\ngod=0\n"), "watch: ViceMenu's own write is skipped");
        check(!FileWatch::changed("", "[menu]\ngod=0\n"), "watch: an empty read (mid-write) is skipped");
    }

    // #18: "Give every weapon" gives the wheel's weapons only; tools, sports items and Other are left to their groups.
    {
        int every = 0, all = 0, melee = 0;
        bool leftOut = true;
        for (auto& g : kWeapons) {
            all += g.count;
            if (g.every) every += g.count;
            if (!strcmp(g.title, "Melee")) melee = g.every;
            if (!strcmp(g.title, "Tools") || !strcmp(g.title, "Sports") || !strcmp(g.title, "Other")) leftOut &= !g.every;
        }
        check(all == 117 && every == 96, "weapons: every weapon is 96 of the 117");
        check(leftOut && melee, "weapons: tools, sports and other are left out of every weapon, melee is not");
    }

    // Static previews are optional. A failed lookup and a successful registration are both cached.
    {
        PreviewCache cache;
        std::vector<std::string> paths;
        auto load = [&](const std::string& path) {
            paths.push_back(path);
            if (path == "VicePreviews\\vehicles\\demo.webp") return 0;
            if (path == "VicePreviews\\props\\demo.png") return 7;
            return -1;
        };
        const Preview car{Preview::Vehicle, 1, "demo"}, prop{Preview::Prop, 1, "demo"};
        const Preview item{Preview::Weapon, 0xabcd};
        check(cache.texture({}, load) == -1 && paths.empty(), "rows without previews skip lookup");
        check(cache.texture(car, load) == 0 && cache.texture(car, load) == 0 && paths.size() == 1,
              "WebP first, texture zero is valid and cached");
        check(cache.texture(prop, load) == 7 && paths.size() == 3 && paths[1] == "VicePreviews\\props\\demo.webp",
              "category separates keys, PNG fallback");
        check(cache.texture(item, load) == -1 && cache.texture(item, load) == -1 && paths.size() == 5 &&
                  paths[3] == "VicePreviews\\weapons\\0000abcd.webp" && paths[4] == "VicePreviews\\weapons\\0000abcd.png",
              "inventory filenames use eight lowercase hex digits, missing files stay quiet");
    }

    printf(g_fail ? "FAIL: %d\n" : "PASS\n", g_fail);
    return g_fail ? 1 : 0;
}
