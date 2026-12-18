// The event bus (eventSubscribe, eventUnsubscribe, eventEmit; docs/PLUGINS.md "Events"), shared by plugins and
// ViceMenu's Lua mods, and the built-in game events ViceHook raises itself.
//
// An event is a name (1 to 128 bytes: letters, digits, _ : . -) and a UTF-8 text, JSON by convention, up to 32 KiB.
// eventEmit may be called from any thread: the event is queued and handed to every subscriber on the script thread at
// the start of the next tick, in the order emitted. Each handler runs as its plugin's script (it may call natives but
// not wait) and is guarded: one that faults is dropped and named in ViceHook.log.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "../sdk/inc/natives.h"
#include "core.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr size_t kMaxName = 128, kMaxPayload = 32 * 1024, kMaxQueue = 1024, kMaxSubs = 4096;

struct Sub {
    int id;
    HMODULE module;
    std::string name;  // "*": every event
    VhEventHandler fn;
    void* ctx;
};
struct Event {
    std::string name, json;
    HMODULE skip;  // eventEmitFrom: this module's subscriptions don't get it
};

std::mutex g_lock;
std::vector<Sub> g_subs;
std::deque<Event> g_queue;
int g_nextId = 1;
bool g_fullSaid;

bool validName(const char* s) {
    if (!s || !*s) return false;
    size_t n = 0;
    for (const char* p = s; *p; ++p, ++n) {
        const char c = *p;
        if (n >= kMaxName) return false;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == ':' ||
              c == '.' || c == '-'))
            return false;
    }
    return true;
}

bool validUtf8(const char* s, size_t n) {
    for (size_t i = 0; i < n;) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (!len || i + len > n || (c < 0x80 && c == 0)) return false;
        for (size_t k = 1; k < len; k++)
            if ((static_cast<unsigned char>(s[i + k]) >> 6) != 2) return false;
        i += len;
    }
    return true;
}

// One handler call, guarded. No C++ objects here (__try).
bool callGuarded(VhEventHandler fn, const char* name, const char* json, void* ctx) {
    __try {
        fn(name, json, ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Delivery {
    const Sub* sub;
    const Event* ev;
    bool ok;
};
void deliverOne(void* p) {
    auto* d = static_cast<Delivery*>(p);
    d->ok = callGuarded(d->sub->fn, d->ev->name.c_str(), d->ev->json.c_str(), d->sub->ctx);
}

// ---- the built-in game events ------------------------------------------------------------------------------------

struct Seen {
    bool have = false;
    Entity ped;
    bool dead = false, inVehicle = false;
    int wanted = 0;
    int mission = -1;  // -1 unknown
    int saving = -1;
    ULONGLONG flowAt = 0;
    ULONGLONG flowEvery = 500;  // the mission check's interval: 20 times what the last one took, at least 0.5 s
} g_seen;

// The mission check (getFlowState) searches the script heaps: up to 1 GB, 100 to 300 ms on a heap of a long session.
// Twice a second, that made the game stutter whenever ViceMenu was loaded (0.12.0 to 0.14.0). So it runs only while
// a subscriber names mission_started or mission_ended: "*" alone (ViceMenu's, which hands events on to Lua mods)
// doesn't start it.
bool missionWanted(const std::vector<Sub>& subs) {
    for (const Sub& s : subs)
        if (s.name == "mission_started" || s.name == "mission_ended") return true;
    return false;
}

void emit(const char* name, const std::string& json = "{}") { eventEmit(name, json.c_str()); }

// On the script thread, as ViceHook's own script. Only while something is subscribed. ARG: a bool, missionWanted.
void poll(void* arg) {
    const bool wantMission = *static_cast<const bool*>(arg);
    const Ped ped = PLAYER::PLAYER_PED_ID();
    if (!ped.valid()) return;
    const bool dead = PED::IS_PED_DEAD_OR_DYING(ped, TRUE) != FALSE;
    const bool inVehicle = PED::GET_VEHICLE_PED_IS_USING(ped, FALSE).valid();
    const int wanted = PLAYER::GET_PLAYER_WANTED_LEVEL(ped);  // takes the player's ped here, as ViceMenu's wanted cheats do
    int saving = autosaveRunning();
    if (static int logged = -2; saving != logged) {  // each change, for ViceHook.log: a save the events missed shows here
        vhLog("events: the autosave job's state %d -> %d", logged, saving);
        logged = saving;
    }
    int mission = g_seen.mission;
    if (!wantMission) {
        mission = g_seen.mission = -1;  // nobody asks: a later subscriber starts from a fresh check, not a stale state
    } else if (storyLayoutKnown() && GetTickCount64() - g_seen.flowAt >= g_seen.flowEvery) {
        const double t0 = perfMs();
        VhFlow f{};
        if (getFlowState(&f) && f.running && !f.busy) mission = f.ticking ? 0 : 1;
        const double ms = perfMs() - t0;
        g_seen.flowAt = GetTickCount64();
        g_seen.flowEvery = std::clamp<ULONGLONG>(static_cast<ULONGLONG>(ms * 20), 500, 60000);  // at most 5% of the time
        if (static bool told; ms > 50 && !std::exchange(told, true))
            vhLog("events: the mission check took %.0f ms (it searches the script heaps): one every %.1f s from now",
                  ms, g_seen.flowEvery / 1000.0);
    }
    if (g_seen.have) {
        if (ped != g_seen.ped || (g_seen.dead && !dead)) emit("player_spawned");
        if (dead && !g_seen.dead) emit("player_died");
        if (inVehicle != g_seen.inVehicle) emit(inVehicle ? "entered_vehicle" : "left_vehicle");
        if (wanted != g_seen.wanted)
            emit("wanted_changed", "{\"level\":" + std::to_string(wanted) + ",\"was\":" + std::to_string(g_seen.wanted) + "}");
        if (mission >= 0 && g_seen.mission >= 0 && mission != g_seen.mission) emit(mission ? "mission_started" : "mission_ended");
        if (saving >= 0 && g_seen.saving >= 0 && saving != g_seen.saving) emit(saving ? "save_started" : "save_done");
    }
    g_seen.have = true;
    g_seen.ped = ped, g_seen.dead = dead, g_seen.inVehicle = inVehicle, g_seen.wanted = wanted;
    // A poll that can't tell (-1) keeps the last known state: else a save that ended after one such poll gave no
    // save_done (seen under VIctory on 2026-12-16: save_started, then autosaveRunning 0, and nothing)
    if (mission >= 0) g_seen.mission = mission;
    if (saving >= 0) g_seen.saving = saving;
}

}  // namespace

// The tick, before the scripts run: the game events, then every queued event to its subscribers.
void eventsTick(bool game) {
    std::vector<Sub> subs;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        subs = g_subs;
    }
    if (subs.empty()) {
        g_seen = Seen();  // a later subscriber starts from what is then, not from a stale state
        std::lock_guard<std::mutex> lock(g_lock);
        g_queue.clear();
        return;
    }
    bool wantMission = missionWanted(subs);
    if (game) asScriptOf(nullptr, poll, &wantMission);
    std::deque<Event> events;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        events.swap(g_queue);
        g_fullSaid = false;
    }
    for (const Event& ev : events) {
        for (const Sub& s : subs) {
            if ((s.name != "*" && s.name != ev.name) || (ev.skip && s.module == ev.skip)) continue;
            {
                std::lock_guard<std::mutex> lock(g_lock);  // unsubscribed by an earlier handler
                bool still = false;
                for (auto& x : g_subs) still |= x.id == s.id;
                if (!still) continue;
            }
            Delivery d{&s, &ev, true};
            asScriptOf(s.module, deliverOne, &d);
            if (!d.ok) {
                vhLog("event handler %p of module %p faulted on \"%s\": unsubscribed", reinterpret_cast<void*>(s.fn),
                      s.module, ev.name.c_str());
                eventUnsubscribe(s.id);
                pluginFault(s.module, "an event handler");
            }
        }
    }
}

bool eventsWantMission() {
    std::lock_guard<std::mutex> lock(g_lock);
    return missionWanted(g_subs);
}

// A plugin is unloaded: its subscriptions go.
void eventsDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_subs.erase(std::remove_if(g_subs.begin(), g_subs.end(), [&](const Sub& s) { return s.module == module; }),
                 g_subs.end());
}

VH_API int eventSubscribe(HMODULE module, const char* name, VhEventHandler handler, void* ctx) {
    if (!handler || !(name && (strcmp(name, "*") == 0 || validName(name)))) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_subs.size() >= kMaxSubs) return 0;
    const int id = g_nextId++;
    g_subs.push_back({id, module, name, handler, ctx});
    return id;
}

VH_API BOOL eventUnsubscribe(int id) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto it = g_subs.begin(); it != g_subs.end(); ++it)
        if (it->id == id) {
            g_subs.erase(it);
            return TRUE;
        }
    return FALSE;
}

VH_API BOOL eventEmit(const char* name, const char* json) { return eventEmitFrom(name, json, nullptr); }

bool eventEmitFrom(const char* name, const char* json, HMODULE skip) {
    if (!validName(name)) return FALSE;
    if (!json) json = "null";
    const size_t n = strlen(json);
    if (n > kMaxPayload || !validUtf8(json, n)) return FALSE;
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_subs.empty()) return TRUE;  // nobody listens: nothing to keep
    if (g_queue.size() >= kMaxQueue) {
        if (!g_fullSaid) vhLog("events: more than %zu in one frame, \"%s\" and later ones dropped", kMaxQueue, name);
        g_fullSaid = true;
        return FALSE;
    }
    g_queue.push_back({name, json, skip});
    return TRUE;
}
