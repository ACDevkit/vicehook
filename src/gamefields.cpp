// Game functions and fields by name (B25), so a plugin or a Lua mod doesn't keep offsets of one build.
//
// gameFn("uilog.objective.set") gives an engine function or global from the pattern table (patterns.cpp), by a name
// that stays the same when the pattern changes. gameField* read and write a field of an entity's object. Each field is
// read out of the code of a native that reads or writes it, and the bytes around it are checked, the way vehparts.cpp
// reads the part list. So a build whose code differs is found out, and its fields say "unavailable" with the reason,
// instead of pointing at the wrong bytes. Nothing here is a fixed address.
//
// Build 1.0.2.1 (tests/selftest.cpp checks the decoding against that exe):
//   vehicle.top_speed_modifier  MODIFY_VEHICLE_TOP_SPEED: handler +0x4A8BE20 -> +0x4AA60F0 (entity -> object +0xD35050)
//                               -> +0x310FA10 (object+0x9C -> component +0x4DB7A10) -> +0x3D52930: float at +0x460
//   vehicle.siren.state         IS_VEHICLE_SIREN_ON: handler +0x4A8A7E0 -> +0x4AA6E70 (entity -> object, object+0x9C
//                               -> component +0x4E9DBE0): byte at +0x60; the game counts the siren on when (byte & 0x38)
//   ped.knock_off_vehicle       SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE: handler +0x4BF8DA0 (entity -> ped +0x526E340)
//                               -> +0x4C034C0 -> +0x4C03500 (ped -> component +0x1B61240): bits 0-2 of the dword at +0xB08
#define VICEHOOK_BUILDING

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

uint8_t* rel32(uint8_t* insn, int len) { return insn + len + *reinterpret_cast<int32_t*>(insn + len - 4); }
uint32_t u32at(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

uint8_t* find(uint8_t* from, size_t n, const char* bytes, size_t len) {
    for (size_t i = 0; i + len <= n; i++)
        if (memcmp(from + i, bytes, len) == 0) return from + i;
    return nullptr;
}
#define FIND(from, n, lit) find(from, n, lit, sizeof(lit) - 1)

// ---- functions and globals: public names over the pattern table

struct FnName { const char* name; EnginePattern p; };
constexpr FnName kFns[] = {
    {"uilog.objective.set", P_OBJECTIVE_SET},     {"uilog.objective.clear", P_OBJECTIVE_CLEAR},
    {"uilog.hint.builder", P_HINT_BUILDER},       {"uilog.subtitle.add", P_SUBTITLE_ADD},
    {"uilog.subtitle.remove", P_SUBTITLE_REMOVE}, {"uilog.subtitle.data", P_SUBTITLE_DATA},
    {"uilog.notice.tip_ctor", P_TIP_CTOR},        {"uilog.notice.toast_ctor", P_TOAST_CTOR},
    {"uilog.prompt.lookup", P_PROMPT_LOOKUP},     {"uilog.prompt.set_text", P_PROMPT_SET_TEXT},
    {"text.label.lookup", P_TEXT_LOOKUP},         {"text.label.of", P_TEXT_OF_LABEL},
    {"world.pool.peds", P_PED_POOL},              {"world.pool.vehicles", P_VEHICLE_POOL},
    {"world.pool.objects", P_OBJECT_POOL},        {"world.pool.blips", P_BLIP_POOL},
    {"entity.handle", P_ENTITY_HANDLE},           {"entity.ref", P_ENTITY_REF},
    {"pickup.resolve", P_PICKUP_RESOLVE},         {"item.definition", P_ITEM_DEFINITION},
    {"item.lookup", P_ITEM_LOOKUP},               {"inventory.local", P_LOCAL_INVENTORY},
    {"inventory.for_each", P_INVENTORY_FOR_EACH}, {"inventory.ready", P_INVENTORY_READY},
    {"money.pay_credit", P_PAY_CREDIT},           {"money.pay_out", P_PAY_OUT},
    {"shop.catalog", P_SHOP_CATALOG},             {"timecycle.vars", P_TC_VARS},
    {"timecycle.manager", P_TC_MANAGER},          {"timecycle.push", P_TC_PUSH},
    {"script.call", P_SCRIPT_CALL},               {"ped.skeleton", P_SKELETON},
};

// ---- fields

enum FieldType { F_FLOAT, F_BYTE, F_BITS };
enum GetterKind { G_BY_ID, G_BY_OBJECT };  // the component from the object's id (at objId), or from the object itself

struct Field {
    const char* name;
    const char* entity;  // "vehicle" or "ped": what gameFieldGet takes
    FieldType type;
    uint32_t mask;       // F_BITS: the bits it is
    bool (*decode)(Field& f, const char** why);
    // filled by decode
    uint8_t* lookup;     // entity -> object
    uint32_t objId;      // G_BY_ID: the object's component id
    GetterKind kind;
    uint8_t* getter;     // -> the component the field is in
    uint32_t offset;
};

using LookupFn = uint8_t* (*)(const Entity*);
using ById = uint8_t* (*)(uint32_t);
using ByObject = uint8_t* (*)(uint8_t*);

// The handler's own call after it copies the entity (vmovaps [rcx], xmm0; call)
uint8_t* innerOf(uint64_t native, const char** why) {
    auto* h = static_cast<uint8_t*>(nativeHandler(native));
    *why = "its native is not there";
    if (!h) return nullptr;
    *why = "its native is hooked (a trace on it?)";
    if (h[0] == 0xE9 || h[0] == 0xFF) return nullptr;
    *why = "its native's handler has changed";
    uint8_t* p = FIND(h, 0x60, "\xC5\xF8\x29\x01\xE8");
    return p ? rel32(p + 4, 5) : nullptr;
}

bool decodeTopSpeed(Field& f, const char** why) {
    uint8_t* in = innerOf(0x8B353295CA526C73ull, why);  // MODIFY_VEHICLE_TOP_SPEED
    if (!in) return false;
    *why = "the top speed code has changed";
    uint8_t* p = FIND(in, 0x40, "\x48\x8D\x4C\x24\x20");  // lea rcx, [rsp+0x20]: the entity
    uint8_t* c = p ? FIND(p, 0x10, "\xE8") : nullptr;
    if (!c) return false;
    f.lookup = rel32(c, 5);
    p = FIND(c, 0x30, "\x48\x89\xC1\x48\x83\xC4");  // mov rcx, rax; add rsp, N; jmp
    if (!p || p[7] != 0xE9) return false;
    uint8_t* t = rel32(p + 7, 5);
    if (t[0] == 0xE9 || memcmp(t + 0xA, "\x8B\x89", 2) != 0) return false;  // mov ecx, [rcx + id]
    f.objId = u32at(t + 0xC);
    p = FIND(t + 0x10, 0x20, "\xE8");
    if (!p) return false;
    f.kind = G_BY_ID, f.getter = rel32(p, 5);
    p = FIND(p, 0x50, "\x48\x89\xC1");  // mov rcx, rax: the component, then the clamp, then jmp store
    uint8_t* j = p ? FIND(p, 0x30, "\x48\x83\xC4\x38\xE9") : nullptr;
    if (!j) return false;
    uint8_t* s = rel32(j + 4, 5);
    // vmovss xmm0, [rcx + off]; vucomiss; jne; jp; ret; vmovss [rcx + off], xmm1; ret
    if (memcmp(s, "\xC5\xFA\x10\x81", 4) != 0 || memcmp(s + 0x11, "\xC5\xFA\x11\x89", 4) != 0) return false;
    f.offset = u32at(s + 4);
    return u32at(s + 0x15) == f.offset;
}

bool decodeSiren(Field& f, const char** why) {
    uint8_t* in = innerOf(0x2BD8340A7E0612F6ull, why);  // IS_VEHICLE_SIREN_ON
    if (!in) return false;
    *why = "the siren code has changed";
    uint8_t* p = FIND(in, 0x30, "\x48\x8D\x4C\x24\x28\xE8");
    if (!p) return false;
    f.lookup = rel32(p + 5, 5);
    p = FIND(p, 0x20, "\x8B\x88");  // mov ecx, [rax + id]; call component
    if (!p || p[6] != 0xE8) return false;
    f.objId = u32at(p + 2);
    f.kind = G_BY_ID, f.getter = rel32(p + 6, 5);
    p = FIND(p + 11, 0x20, "\x8A\x48");  // mov cl, [rax + off]; add rsp; jmp state
    if (!p) return false;
    f.offset = p[2];
    uint8_t* j = FIND(p, 0x10, "\xE9");
    if (!j) return false;
    uint8_t* st = rel32(j, 5);
    if (st[0] != 0xF6 || st[1] != 0xC1 || memcmp(st + 3, "\x0F\x95\xC0\xC3", 4) != 0) return false;  // test cl, M; setne
    return true;
}

bool decodeKnockOff(Field& f, const char** why) {
    auto* h = static_cast<uint8_t*>(nativeHandler(0xE4B883B7859ACA96ull));  // SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE
    *why = "its native is not there";
    if (!h) return false;
    *why = "its native is hooked (a trace on it?)";
    if (h[0] == 0xE9 || h[0] == 0xFF) return false;
    *why = "its native's handler has changed";
    uint8_t* p = FIND(h, 0x50, "\x48\x8D\x4C\x24\x20\xE8");
    if (!p) return false;
    f.lookup = rel32(p + 5, 5);
    p = FIND(p, 0x20, "\x89\xF2\xE8");  // mov edx, esi; call set
    if (!p) return false;
    uint8_t* s1 = rel32(p + 2, 5);
    *why = "the knock-off code has changed";
    if (!FIND(s1, 0x20, "\x83\xFF\x04")) return false;  // cmp edi, 4: values 0 to 4
    p = FIND(s1, 0x40, "\x89\xFA\x48\x83\xC4");          // mov edx, edi; add rsp, N; pop; pop; jmp
    uint8_t* j = p ? FIND(p, 0x10, "\xE9") : nullptr;
    if (!j) return false;
    uint8_t* s2 = rel32(j, 5);
    p = FIND(s2, 0x20, "\xE8");
    if (!p) return false;
    f.kind = G_BY_OBJECT, f.getter = rel32(p, 5);
    p = FIND(p, 0x20, "\x8B\x80");  // mov eax, [rax + off]
    if (!p) return false;
    f.offset = u32at(p + 2);
    uint8_t* w = FIND(p, 0x20, "\x89\x86");  // mov [rsi + off], eax
    if (!FIND(p, 0x20, "\x83\xE1\x07") || !w || u32at(w + 2) != f.offset) return false;
    f.mask = 7;
    return true;
}

Field g_fields[] = {
    {"vehicle.top_speed_modifier", "vehicle", F_FLOAT, 0, decodeTopSpeed},
    {"vehicle.siren.state", "vehicle", F_BYTE, 0, decodeSiren},
    {"ped.knock_off_vehicle", "ped", F_BITS, 0, decodeKnockOff},
};
constexpr int kFieldCount = sizeof(g_fields) / sizeof(g_fields[0]);
bool g_ok[kFieldCount];
const char* g_why[kFieldCount];
std::once_flag g_decoded;

void decodeAll() {
    std::call_once(g_decoded, [] {
        int n = 0;
        for (int i = 0; i < kFieldCount; i++) {
            const char* why = "";
            __try {
                g_ok[i] = g_fields[i].decode(g_fields[i], &why);
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                g_ok[i] = false, why = "reading its native's code faulted";
            }
            g_why[i] = g_ok[i] ? "" : why;
            if (g_ok[i]) n++;
            else vhLog("game field %s: unavailable: %s", g_fields[i].name, why);
        }
        vhLog("game fields: %d of %d confirmed for this build", n, kFieldCount);
    });
}

int fieldIndex(const char* name) {
    if (!name) return -1;
    for (int i = 0; i < kFieldCount; i++)
        if (strcmp(g_fields[i].name, name) == 0) return i;
    return -1;
}

// True when E is the kind of entity F belongs to, as the game's IS_ENTITY_A_PED or IS_ENTITY_A_VEHICLE says
bool rightKind(const Field& f, Entity e) {
    nativeInit(strcmp(f.entity, "ped") == 0 ? 0xD225B15A307E896Eull : 0xA03313B33C26950Bull);
    nativePush64(e.a), nativePush64(e.b);
    return (nativeCall()[0] & 0xFF) != 0;
}

// The field's address in E's object, or null. Calls the game's own lookups: script thread.
uint8_t* fieldAt(const Field& f, Entity e) {
    if (!rightKind(f, e)) return nullptr;
    __try {
        uint8_t* obj = reinterpret_cast<LookupFn>(f.lookup)(&e);
        if (!obj) return nullptr;
        uint8_t* comp = f.kind == G_BY_ID ? reinterpret_cast<ById>(f.getter)(u32at(obj + f.objId))
                                          : reinterpret_cast<ByObject>(f.getter)(obj);
        return comp ? comp + f.offset : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool readField(const Field& f, uint8_t* at, double* v) {
    __try {
        if (f.type == F_FLOAT) { float x; memcpy(&x, at, 4); *v = x; }
        else if (f.type == F_BYTE) *v = at[0];
        else *v = u32at(at) & f.mask;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool writeField(const Field& f, uint8_t* at, double v) {
    __try {
        if (f.type == F_FLOAT) { const float x = static_cast<float>(v); memcpy(at, &x, 4); }
        else if (f.type == F_BYTE) at[0] = static_cast<uint8_t>(v);
        else { const uint32_t w = (u32at(at) & ~f.mask) | (static_cast<uint32_t>(v) & f.mask); memcpy(at, &w, 4); }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int say(char* out, int cap, const char* text) {
    if (out && cap > 0) snprintf(out, cap, "%s", text);
    return 0;
}

}  // namespace

// For selftest: decode one field against the running image, without the once-only cache
bool gameFieldDecode(const char* name, uint32_t* offset, uint8_t** getter, uint8_t** lookup, const char** why) {
    const int i = fieldIndex(name);
    *why = "no field of that name";
    if (i < 0) return false;
    Field f = g_fields[i];
    const bool ok = f.decode(f, why);
    if (ok) *why = "confirmed";
    *offset = f.offset, *getter = f.getter, *lookup = f.lookup;
    return ok;
}

VH_API void* gameFn(const char* name) {
    if (!name) return nullptr;
    for (const FnName& f : kFns)
        if (strcmp(f.name, name) == 0) return pattern(f.p).at;
    return nullptr;
}

VH_API int gameFieldInfo(const char* name, char* out, int cap) {
    const int i = fieldIndex(name);
    if (i < 0) return say(out, cap, "no game field of that name"), -1;
    decodeAll();
    if (!g_ok[i]) {
        char why[160];
        snprintf(why, sizeof(why), "unavailable: %s", g_why[i]);
        return say(out, cap, why);
    }
    const Field& f = g_fields[i];
    char what[160];
    snprintf(what, sizeof(what), "%s of a %s, at +0x%X of its component", f.type == F_FLOAT ? "a float" : f.type == F_BYTE ? "a byte" : "bits",
             f.entity, f.offset);
    say(out, cap, what);
    return 1;
}

VH_API BOOL gameFieldGet(Entity e, const char* name, double* value) {
    const int i = fieldIndex(name);
    if (i < 0 || !value) return FALSE;
    decodeAll();
    if (!g_ok[i]) return FALSE;
    uint8_t* at = fieldAt(g_fields[i], e);
    return at && readField(g_fields[i], at, value) ? TRUE : FALSE;
}

VH_API BOOL gameFieldSet(Entity e, const char* name, double value) {
    const int i = fieldIndex(name);
    if (i < 0) return FALSE;
    decodeAll();
    if (!g_ok[i]) return FALSE;
    uint8_t* at = fieldAt(g_fields[i], e);
    return at && writeField(g_fields[i], at, value) ? TRUE : FALSE;
}
