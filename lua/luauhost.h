// VISE's Luau scripts on ViceHook (row L3, docs/luau.md): every scripts\*.luau runs in a Luau VM of its own, with a
// `vise` table that does what VISE's documents say each function does, through ViceHook (the same lh::Game the Lua
// host uses). Our own code; only Luau itself (Roblox, MIT) comes from outside. Script thread only.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../menu/luahost.h"  // lh::Game

struct lua_State;

namespace lu {

struct Script {
    std::string name;   // the file's stem: what the log names, and its .data\<name>.json
    std::wstring path;
    uint64_t stamp = 0;  // size and time of the file: a change reloads it
    lua_State* L = nullptr;
    bool on = false;
    std::string error;
    struct Tick { int fn; lua_State* co = nullptr; int coRef = -1; uint64_t due = 0; };
    std::vector<Tick> ticks;         // vise.on_tick: each a coroutine; vise.wait parks it until DUE
    std::vector<int> unloadFns;      // vise.on_unload
    struct Timer { int id; uint64_t due, every; int fn; };
    std::vector<Timer> timers;
    int nextId = 1;
    struct Sub { int id; std::string name; int fn; };
    std::vector<Sub> subs;           // vise.events.on
    std::vector<int> uiFns;          // vise.ui.on_hud and on_menu: called each frame
    std::vector<std::string> exports;  // names it provides through vise.exports
    std::vector<int> sounds;
    std::vector<uint32_t> labels;    // vise.gameui.text_set and text_key: given back when the script closes
    std::vector<int> prompts;        // vise.gameui.prompt: hidden when the script closes
    // vise.gameui.group, and a notice with answers: a prompt per choice on A, B, X and Y. ID is the group's own id, or
    // the notice's id for answers (NOTICE then holds the notice's kind for cancel).
    struct Choice { int id; std::vector<int> prompts; bool notice; };
    std::vector<Choice> choices;
    int store = -1;                  // vise.storage: its table in the registry, read from .data\<name>.json on first use
    bool down[256] = {}, pressed[256] = {};  // vise.input, per script: what changed since its last tick
    size_t mem = 0;
    int64_t budget = 0;
    uint64_t tickMs = 0;             // time in its handlers, for vise.perf
    class Host* host = nullptr;
};

class Host {
public:
    // A VISE:: native of VISE's own (VISE::_SHOW_HINT ...): its arguments as cells, its first result cell out.
    // Returns false when ViceHook has no such thing (the script gets an error it can pcall).
    using Builtin = std::function<bool(const uint64_t* cells, int n, uint64_t* ret, std::string* why)>;

    explicit Host(lh::Game& game) : game_(game) { builtinDefaults(); }
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    // Loads every *.luau in DIR (modules for require in DIR\lib). Returns how many run.
    int loadAll(const std::wstring& dir);
    void addBuiltin(const std::string& name, Builtin fn) { builtins_[name] = std::move(fn); }
    void frame();                                       // reloads edited files, events, timers, ticks, ui
    void key(int vk, bool down);                        // a key going down or up, from the keyboard handler
    void event(const std::string& name, const std::string& json);  // from the bus
    void close(const char* reason = nullptr);           // reason for vise.on_unload: "reload", "removed", "shutdown"

    std::vector<std::unique_ptr<Script>>& scripts() { return scripts_; }
    Script* find(const std::string& name);
    lh::Game& game() { return game_; }
    const std::wstring& dir() const { return dir_; }
    Builtin* builtin(const std::string& name) { auto it = builtins_.find(name); return it == builtins_.end() ? nullptr : &it->second; }
    std::map<std::string, std::string>& kept() { return kept_; }  // vise.hot.keep, by script, as JSON
    std::map<std::string, std::pair<Script*, int>>& exportsByName() { return exports_; }

    // For the bindings (luauhost.cpp).
    bool run(Script& s, lua_State* L, int nargs);  // calls the function under its args; turns the script off on error
    void fail(Script& s, const std::string& why);
    void dropGameThings(Script& s);  // sounds, labels, prompts and choices go back to the game
    static constexpr size_t kMemCap = 16u << 20;    // per script VM
    static constexpr int64_t kBudget = 50000000;    // VM interrupts per call, about instructions

private:
    void builtinDefaults();  // the VISE:: natives ViceHook has, through the Game
    bool load(Script& s);
    void unload(Script& s, const char* reason);
    bool reload(size_t i);
    void resumeTick(Script& s, Script::Tick& t, double dt);

    lh::Game& game_;
    std::wstring dir_;
    std::vector<std::unique_ptr<Script>> scripts_;
    std::map<std::string, Builtin> builtins_;
    std::map<std::string, std::string> kept_;
    std::map<std::string, std::pair<Script*, int>> exports_;  // name -> owner and its function ref
    std::vector<std::pair<std::string, std::string>> events_;
    bool down_[256] = {};
    uint64_t lastFrame_ = 0, watchedAt_ = 0;
    std::string labelOut_;  // VISE::_GET_TEXT_LABEL's text, until the next call
    std::set<uint32_t> held_;  // VISE::_SET_TIMECYCLE_VAR_OVERRIDE's variables: kept across one script's reload, as in VISE
};

}  // namespace lu
