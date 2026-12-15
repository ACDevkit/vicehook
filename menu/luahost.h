// Lua mods for ViceMenu (docs/lua-api.md): each scripts\<mod>\main.lua beside ViceMenu.asi runs in its own Lua 5.4
// state with a sandbox (no os.execute, io, package, debug; files only in the mod's own folder). A mod that fails is
// turned off alone, with its file and line in ViceHook.log.
//
// The host knows nothing of the game: the game side (ViceMenu, or the stand-in in tests/luatest.cpp) is a Game.
// Script thread only.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../sdk/inc/types.h"

struct lua_State;

namespace lh {

enum ModelKind { VEHICLE, PED, OBJECT };

struct Game {
    virtual ~Game() = default;
    // Calls native ID with CELLS; the first 4 result cells go to RET. False, with WHY, when the game hasn't it.
    virtual bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) = 0;
    virtual void notify(const std::string& text) = 0;
    virtual void log(const std::string& text) = 0;
    virtual bool spawn(ModelKind kind, uint64_t model, Vector3 at, float heading, Entity* out) = 0;
    virtual bool modelInfo(uint64_t key, std::string* name, ModelKind* kind) = 0;
    virtual bool findModel(const std::string& name, uint64_t* key, ModelKind* kind) = 0;
    // The vehicle's part ids. FULL: every part it has, read from the game; else only those set through ViceMenu.
    virtual std::vector<uint32_t> parts(Entity vehicle, bool* full) = 0;
    virtual bool addPart(Entity vehicle, uint32_t id) = 0;
    virtual bool removePart(Entity vehicle, uint32_t id) = 0;
    // ViceMenu's Change model: the player becomes a new ped of ped model KEY, or their own character again. False when
    // it can't (on foot only, KEY not a ped of the spawn lists, the game refused); ViceMenu says why in a notification.
    virtual bool changeModel(uint64_t key) = 0;
    virtual bool backToOwn() = 0;
    virtual uint64_t session() = 0;  // the same for one run of the game, across mod reloads
    virtual uint64_t ticks() = 0;    // milliseconds
    virtual uint32_t version() = 0;  // ViceHook's, 0xMMmmpp
};

struct Item {
    enum Kind { ACTION, TOGGLE, CHOICE, LINK, INFO } kind = INFO;
    std::string label;
    int fn = -2;                  // a Lua function in the registry (LUA_NOREF: none)
    std::shared_ptr<bool> on;     // TOGGLE
    std::shared_ptr<int> value;   // CHOICE: 0-based here, 1-based in Lua
    std::vector<std::string> options;
    int page = -1;                // LINK: index into the mod's pages
};

struct Page {
    std::string title;
    std::vector<Item> items;
    int menu = -1;  // the menu's index for it: the menu keeps this
};

struct Mod {
    std::string folder, name, version, author, minVersion;
    std::wstring dir;
    lua_State* L = nullptr;
    bool on = false;
    std::string error;  // why it is off
    std::vector<Page> pages;
    std::vector<int> frameFns;
    std::vector<std::pair<int, int>> keys;  // virtual-key code, function
    size_t mem = 0;
    int64_t budget = 0;
    class Host* host = nullptr;
};

class Host {
public:
    explicit Host(Game& game) : game_(game) {}
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // Loads every scripts\<mod>\main.lua under DIR, after closing the mods loaded before. Returns how many run.
    int loadAll(const std::wstring& dir);
    void frame();                         // every vh.on_frame function
    bool bound(int vk) const;             // a mod has a hotkey on VK
    bool hotkey(int vk);                  // runs them; false when none
    // A menu item was used: ACTION ran, TOGGLE flipped, CHOICE moved. GEN is generation() when the menu was built.
    void select(uint32_t gen, size_t mod, size_t page, size_t item);
    void answer(const std::string& text); // the reply to vh.ask_text
    void cancelAsk();

    std::vector<std::unique_ptr<Mod>>& mods() { return mods_; }
    Game& game() { return game_; }
    uint32_t generation() const { return gen_; }
    bool takeDirty() { bool d = dirty_; dirty_ = false; return d; }
    // page:open() and vh.back(): taken once by the menu. Open: mod and page index, -1 none.
    bool takeOpen(size_t* mod, size_t* page);
    bool takeBack() { bool b = back_; back_ = false; return b; }
    // vh.ask_text: the menu shows its name page when this is set.
    bool takeAsk(std::string* title, std::string* start);

    // For the Lua functions (luahost.cpp).
    bool run(Mod& m, int nargs);  // calls the function under its NARGS arguments; turns the mod off when it fails
    void markDirty() { dirty_ = true; }
    void requestOpen(Mod& m, size_t page);
    void requestBack() { back_ = true; }
    void requestAsk(Mod& m, const std::string& title, const std::string& start, int fn);

private:
    void close();
    void fail(Mod& m, const std::string& why);
    bool load(Mod& m);

    Game& game_;
    std::vector<std::unique_ptr<Mod>> mods_;
    uint32_t gen_ = 0;
    bool dirty_ = false, back_ = false;
    long openMod_ = -1, openPage_ = -1;
    long askMod_ = -1;
    int askFn_ = -2;
    bool askNew_ = false;
    std::string askTitle_, askStart_;
};

// "0.9.0" -> 0x000900; 0 when it isn't a version.
uint32_t parseVersion(const std::string& s);

}  // namespace lh
