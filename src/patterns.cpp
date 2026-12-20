// Engine functions and globals ViceHook calls or reads that are not natives, found by byte pattern once the game
// image is found, so no address of one build is written into the code. A pattern must match exactly once in the
// image's executable sections: one that doesn't leaves its result empty, the log says why, and the features that
// need it turn themselves off. Every pattern below was taken from build 1.0.2.1 (Xbox Series, PE timestamp
// 1794606036); tests/selftest.cpp checks each against that exe: one match, at the address the code used before.
// "?" stands for a byte that differs between builds: a call target or a rip-relative displacement.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

// The newobj helper's young/old range check (1.0.2.1: newobj +0x40): mov rax, [young space]; mov [rsi], rbx;
// lea rcx, [rax + 0x1FFFFF]; cmp/setbe/cmp/setae/and; cmp cl, 1; jne; sub rsi, [old space]. Both heap globals
// come from this one match.
constexpr char kGcCheck[] =
    "48 8B 05 ? ? ? ? 48 89 1E 48 8D 88 FF FF 1F 00 48 39 D8 0F 96 C0 48 39 D9 0F 93 C1 20 C1 80 F9 01 75 ? 48 2B 35 ? ? ? ?";

// Where the game applies a modifier's rows to this frame's time-cycle values: both the variables' table and the manager
// come from this one match (tc_vars, tc_manager).
constexpr char kTcApply[] =
    "56 85 C9 0F 8E ? ? ? ? C5 FA 10 05 ? ? ? ? 48 8B 05 ? ? ? ? 89 C9 45 31 C0 4C 8D 0D ? ? ? ? 4C 8D 15 ? ? ? ? C5 F0 57 C9 "
    "48 C1 E1 02 48 8D 0C 49 C5 FA 5C C2 EB 26 C5 E2 59 DA C5 DA 59 E0 C5 DA 5F DB 0F 1F 80 00 00 00 00 C4 81 7A 11 9C 99 80 24 00 00";

struct Pattern {
    const char* name;
    const char* bytes;
    int disp;          // -1: the match is the result (a function); else the result is where the rip-relative disp32 at
                       // match + disp points (a global)
    const char* uses;  // the features that turn off without it
};
// Indexed by EnginePattern (core.h).
const Pattern kPatterns[P_COUNT] = {
    // pin: the engine's strong-handle helper void(holder, object), keeps a task object alive (docs/SPAWNING.md 2);
    // build 1.0.2.1 game+0x381A110. Starts push r15/r14/r12/rsi/rdi/rbx; sub rsp, 0x38; mov rdi, rdx; mov eax, [rip].
    {"pin", "41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ? ? ? ?", -1, "spawning, console pin"},
    // unpin: releases that handle, void(holder); build 1.0.2.1 game+0x205D410. Pushes; sub rsp, 0x28;
    // cmp dword [rcx], 0; mov rsi, rcx.
    {"unpin", "41 57 41 56 41 54 56 57 53 48 83 EC 28 83 39 00 48 89 CE", -1, "spawning, console unpin"},
    // script_call: runs a script VM function, (thread, &{u32 offset, u64 program}, argc, args, ret, retc); build
    // 1.0.2.1 game+0x3DE1F10. Pushes; sub rsp, 0x30; mov rax, [rcx+8]; mov rsi, rcx; mov rcx, gs:[0x58] (9 bytes,
    // wildcards: VIctory rewrites it in memory as a call to its TLS thunk and a nop, seen in game 2026-12-11);
    // mov rbx, r9; mov ebp, r8d; mov r14, rdx; mov r15d, [rax+0x348].
    {"script_call", "41 57 41 56 41 54 56 57 55 53 48 83 EC 30 48 8B 41 08 48 89 CE ? ? ? ? ? ? ? ? ? 4C 89 CB 44 89 C5 49 89 D6 44 8B B8 48 03 00 00", -1,
     "flow commands, story cash"},
    // newobj: the VM's object allocator, void(uint64_t* out, type record), which VM case 151 calls; build 1.0.2.1
    // game+0x7CD470. push rsi/rdi/rbx; sub rsp, 0x30; lea rbx, [rsp+0x28]; mov rsi, rcx; mov rdi, rdx; mov rcx, rdx;
    // lea r8, [rsp+0x20].
    {"newobj", "56 57 53 48 83 EC 30 48 8D 5C 24 28 48 89 CE 48 89 D7 48 89 D1 4C 8D 44 24 20", -1, "flow jump"},
    // young_space: the global pointing at the GC's 2 MB young space; build 1.0.2.1 game+0xABCE178 (kGcCheck +3).
    {"young_space", kGcCheck, 3, "flow commands, story cash"},
    // old_space: the global pointing at its 16 MB old space; build 1.0.2.1 game+0xABCE1E8 (kGcCheck +39).
    {"old_space", kGcCheck, 39, "flow commands, story cash"},
    // autosave_job: the global pointing at the free-roam autosave's job, read by the check the game makes before it
    // queues one (build 1.0.2.1 game+0x28BB4E0): cmp byte [blocked], 0; je; xor eax, eax; ret; mov rcx, [job]; mov al, 1;
    // cmp dword [rcx+8], 1 (1: queued or running); je; ret. The global is build 1.0.2.1 game+0x78B2680.
    {"autosave_job", "80 3D ? ? ? ? 00 74 03 31 C0 C3 48 8B 0D ? ? ? ? B0 01 83 79 08 01 74 EE C3", 15,
     "the save guard's check for an autosave being taken (Change model waits for it)"},
    // outfit_request: loads an outfit collection's look, bool(collection, owner, onLoaded, onFailed); build 1.0.2.1
    // game+0x27993D0. Pushes; sub rsp, 0x98; mov esi, ecx; lea rcx, [lock]; mov r14, r9; mov rdi, r8; mov ebx, edx;
    // call; mov ecx, esi; call (the record); test rax, rax; je; cmp byte [rax+0x7B], 1. Seen in VISE (MIT).
    {"outfit_request", "41 56 56 57 53 48 81 EC 98 00 00 00 89 CE 48 8D 0D ? ? ? ? 4D 89 CE 4C 89 C7 89 D3 E8 ? ? ? ? 89 F1 E8 ? ? ? ? 48 85 C0 74 ? 80 78 7B 01", -1,
     "outfitApply, spawnPedOutfit"},
    // pay_credit: the inventory's pay-in, (query, u32* transaction, item, i64 amount, reason, const u8* flags); its
    // first bytes send a positive amount on to the real function and else write "no transaction" and return: test r9,
    // r9; jg; mov eax, [no_transaction]; mov [rdx], eax; ret. Build 1.0.2.1 game+0x11FC930. Seen in VISE (MIT).
    {"pay_credit", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", -1, "moneyAdd"},
    // no_transaction: the id a transaction keeps when none was made, from the same bytes; build 1.0.2.1 game+0xAB3CD80.
    {"no_transaction", "4D 85 C9 0F 8F ? ? ? ? 8B 05 ? ? ? ? 89 02 C3", 11, "moneyAdd"},
    // local_inventory: the player's own inventory, CInventory*(); mov rax, [player]; test; je; mov ecx, [rax+0x9C];
    // jmp (by its id); xor eax, eax; ret; then the next function's first bytes, as one other function starts the same
    // way. Build 1.0.2.1 game+0x2EDE700.
    {"local_inventory", "48 8B 05 ? ? ? ? 48 85 C0 74 0B 8B 88 9C 00 00 00 E9 ? ? ? ? 31 C0 C3 CC CC CC CC CC CC 41 57 41 56 56 57 53 48 83 EC 20 0F B6 42 30", -1,
     "moneyAdd"},
    // pay_out: the inventory's pay-out, (transactions, u32* transaction, item, i64 amount, reason, const u8* flags), where
    // transactions+8 is pay_credit's query; it takes only five reasons (0x518E5C1C is the one the game passes when it
    // uses up an item). Pushes; sub rsp, 0x50; test r9, r9; je; mov ebp, [rsp+0xA0]; mov esi, r8d; mov rdi, rcx;
    // cmp ebp, imm. Build 1.0.2.1 game+0x11FC840.
    {"pay_out", "41 56 56 57 55 53 48 83 EC 50 4D 85 C9 0F 84 ? ? ? ? 8B AC 24 A0 00 00 00 44 89 C6 48 89 CF 81 FD", -1, "moneyAdd (taking)"},
    // ped_pool: the global pointing at the ped pool's header, read by what _GET_NUM_FREE_SLOTS_IN_PED_POOL counts:
    // sub rsp, 0x28; call (its capacity); mov rcx, [pool]; sub eax, [rcx+0x10] (used); ... Build 1.0.2.1
    // game+0xABB6918. The pools' layout was seen in VISE (MIT; docs/architecture/gta6-scarlett-ecs-reference.md).
    {"ped_pool", "48 83 EC 28 E8 ? ? ? ? 48 8B 0D ? ? ? ? 2B 41 10 89 C1 C1 F9 1F", 12, "worldGetAll"},
    // vehicle_pool: a slot lookup in the vehicle pool: mov rcx, [pool]; mov rdi, r8; mov eax, edx; and eax, 0x1FFFF;
    // mov r8, [rcx+0x28] (the slots). Build 1.0.2.1 game+0xABBE8C8.
    {"vehicle_pool", "48 8B 0D ? ? ? ? 4C 89 C7 89 D0 25 FF FF 01 00 4C 8B 41 28 45 8B", 3, "worldGetAll"},
    // object_pool: the same lookup in the object pool: mov rax, [pool]; mov rcx, [rsp+0x20]; and ecx, 0x1FFFF;
    // mov rdx, [rax+0x28]. Build 1.0.2.1 game+0xABBE2E8.
    {"object_pool", "48 8B 05 ? ? ? ? 48 8B 4C 24 20 81 E1 FF FF 01 00 48 8B 50 28 8B", 3, "worldGetAll"},
    // entity_handle: the script handle of an entity, void(entity, out16, mode), mode 2 reads without registering.
    // Pushes; sub rsp, 0x38; vxorps; mov rsi, rdx; mov rdi, rcx; ...; cmp r8d, 2; je; cmp r8d, 1. Build 1.0.2.1
    // game+0x2A6520. Seen in VISE (MIT).
    {"entity_handle", "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E", -1,
     "worldGetAll"},
    // pickup_resolve: what DOES_PICKUP_EXIST asks, CPickup*(const handle16*): calls the registry's owner (+0x08), looks
    // the handle up in its list (+0x28), and takes an entry whose type (vtable +0x08) is 6. worldGetAll walks that list
    // with the same calls. Build 1.0.2.1 game+0x5897A00.
    {"pickup_resolve", "56 48 83 EC 30 48 89 CE E8 ? ? ? ? 48 85 C0 74 ? E8 ? ? ? ? C5 F8 10 06 48 8D 54 24 20 C5 F8 29 02 48 8B 48 20 E8 ? ? ? ? 48 85 C0 74 ? 48 89 C6 48 8B 00 48 89 F1 FF 50 08 66 83 F8 06", -1,
     "worldGetAll (pickups)"},
    // item_definition: an inventory bucket's definition by its pathset hash, const void*(u32): push rsi; mov rax,
    // [definitions]; test; je; movzx edx, word [rax+0xB8]; test; je; mov r8, [rax+0xB0]. Build 1.0.2.1 game+0x3338D40.
    {"item_definition", "56 48 8B 05 ? ? ? ? 48 85 C0 74 ? 0F B7 90 B8 00 00 00 48 85 D2 74 ? 4C 8B 80 B0 00 00 00", -1,
     "moneyAdd (stash and bank)"},
    // objective_set: in UILOG_SET_CACHED_OBJECTIVE's handler, where it writes its own hash and jumps on: mov rax, [rsi];
    // mov rcx, 0xBB8C275AF34A2E1E; mov [rax], rcx; jmp (the body, whose calls lead to the objective's manager, set_text
    // and print, and the UI lock). Build 1.0.2.1 game+0x44CD584. The chain was seen in VISE (MIT).
    {"objective_set", "48 8B 06 48 B9 1E 2E 4A F3 5A 27 8C BB 48 89 08 E9 ? ? ? ?", -1, "hudObjective"},
    // objective_clear: _CLEAR_CACHED_OBJECTIVE's handler, whose call at +0x1A leads to clear. Build 1.0.2.1
    // game+0x44BC7A0.
    {"objective_clear", "56 48 83 EC 20 83 79 10 00 78 ? 48 8D 35 ? ? ? ? 48 89 F1 E8 ? ? ? ? E8 ? ? ? ? 48 89 F1 48 83 C4 20 5E E9 ? ? ? ? 48 8B 01 48 B9 E8 2B 0F 20 07 BE 84 D8 48 89 08 EB", -1,
     "hudObjective"},
    // hint_builder: the game's builder of a hint message (HUD message type 7): pushes; sub rsp, 0x28; lea rax, [rcx+8];
    // lea rsi, [rsp+0x20]; mov [rsi], rax; mov rdi, [rcx]; call (the message manager); mov ecx, 0xF8 (its size); its calls
    // lead to the manager, allocate, the record's constructor (and so its vtables and set_string) and post. Build
    // 1.0.2.1 game+0x44F2520. Seen in VISE (MIT; core/src/hud_hint.cpp).
    {"hint_builder", "41 56 56 57 53 48 83 EC 28 48 8D 41 08 48 8D 74 24 20 48 89 06 48 8B 39 E8 ? ? ? ? B9 F8 00 00 00 48 89 C3", -1,
     "hudHint"},
    // subtitle_add: the subtitle renderer's add, u32(data, ms, const char* utf8) -> handle: pushes; sub rsp, 0x20; mov
    // r14, r8; mov ebp, edx; mov rsi, rcx; mov eax, -2; mov edi, 1; lock xadd [rsi+0xB8], edi (the handle counter).
    // Build 1.0.2.1 game+0x27F76F0. Seen in VISE (MIT; core/src/subtitle.cpp).
    {"subtitle_add", "41 56 56 57 55 53 48 83 EC 20 4D 89 C6 89 D5 48 89 CE B8 FE FF FF FF BF 01 00 00 00 F0 0F C1 BE B8 00 00 00", -1, "hudSubtitle"},
    // subtitle_remove: void(data, u32* handle): mov r8d, [rdx]; test; je; then the command ring's tail and head. Build
    // 1.0.2.1 game+0x27F7D40.
    {"subtitle_remove", "44 8B 02 45 85 C0 0F 84 ? ? ? ? 8B 81 C8 00 00 00 44 8B 89 C4 00 00 00", -1, "hudSubtitle"},
    // subtitle_data: the global pointing at the subtitle renderer's data, read by a thunk that passes it on: mov rcx,
    // [data]; jmp; then the next function's first bytes. Build 1.0.2.1 game+0xAB83DC8.
    {"subtitle_data", "48 8B 0D ? ? ? ? E9 ? ? ? ? CC CC CC CC 56 57 48 83 EC 38 4C", 3, "hudSubtitle"},
    // tip_ctor and toast_ctor: the constructors of HUD messages of type 4 (a tip) and 11 (a toast), 0x68 bytes each:
    // push rsi; sub rsp, 0x20; mov edx, TYPE; mov rsi, rcx; call (the base); its two vtables; +0x58 and +0x60 (its text)
    // zeroed. Build 1.0.2.1 game+0x237EA50 and game+0x5A7A130. Seen in VISE (MIT; core/src/game_ui.cpp).
    {"tip_ctor", "56 48 83 EC 20 BA 04 00 00 00 48 89 CE E8 ? ? ? ? 48 8D 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 89 06 48 89 4E 10 C7 46 58 00 00 00 00 48 C7 46 60 00 00 00 00 48 89 F0", -1, "hudNotice"},
    {"toast_ctor", "56 48 83 EC 20 BA 0B 00 00 00 48 89 CE E8 ? ? ? ? 48 8D 05 ? ? ? ? 48 8D 0D ? ? ? ? 48 89 06 48 89 4E 10 C7 46 58 00 00 00 00 48 C7 46 60 00 00 00 00 48 89 F0", -1, "hudNotice"},
    // prompt_lookup: a prompt of the prompt manager by its handle, void*(int32): push rsi; sub rsp, 0x20; call; test rax,
    // rax; je; ... mov edx, 0x658AF017; ... call [r8+8]. Build 1.0.2.1 game+0x29E8D30. Seen in VISE (MIT).
    {"prompt_lookup", "56 48 83 EC 20 E8 ? ? ? ? 48 85 C0 74 1B 4C 8B 00 48 89 C1 BA 17 F0 8A 65 48 89 C6 41 FF 50 08", -1, "hudPrompt"},
    // prompt_set_text: a prompt's label as literal text, void(prompt, u32 label, const char* text): test rcx, rcx; je;
    // test r8, r8; jne; jmp; mov rdx, r8; jmp. Build 1.0.2.1 game+0x508D30.
    {"prompt_set_text", "48 85 C9 74 12 4D 85 C0 75 05 E9 ? ? ? ? 4C 89 C2 E9 ? ? ? ? C3", -1, "hudPrompt"},
    // blip_pool: the global pointing at the map markers' pool, read by a slot lookup: mov r14, [pool]; mov rdx,
    // [r14+0x28] (the slots' flags); mov ecx, ebx; mov rdi, [r14] (the entries); and ecx, 0xFFFFFF. Build 1.0.2.1
    // game+0x7BC6828. The pool's layout was seen in VISE (MIT; core/src/game_ui.cpp).
    {"blip_pool", "4C 8B 35 ? ? ? ? 49 8B 56 28 89 D9 49 8B 3E 81 E1 FF FF FF 00 8B", 3, "mapMarkerInfo"},
    // text_lookup: the game's text label lookup, entry*(table*, u32 label, u8 exact, table* found); build 1.0.2.1
    // game+0x37580D0. Its callers (text_of_label below) ask the entry for its text through vtable slot 1, (entry, 0,
    // record), and read the text pointer at record+0x18; textlabel.cpp's entries answer the same way.
    {"text_lookup", "41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 78 C5 F9 7F 74 24 60 4C 89", -1, "textLabelSet"},
    // text_of_label: a label's text, const char*(table*, u32 label, u8), under the text lock: push r15/r14/rsi/rdi/rbx;
    // sub rsp, 0x20; lea r14, [lock]; mov rdi, rcx; mov ebx, r8d; mov esi, edx; mov rcx, r14; call (lock); then the
    // lookup and the entry's text. Build 1.0.2.1 game+0xB85CF0.
    {"text_of_label", "41 57 41 56 56 57 53 48 83 EC 20 4C 8D 35 ? ? ? ? 48 89 CF 44 89 C3 89 D6 4C 89 F1 E8 ? ? ? ? 48 89 F9 89 F2 45 31 C0 45 31 FF E8", -1, "textLabelGet"},
    // inventory_for_each: calls a closure for each entry of an inventory bucket, void(inventory, definition, closure),
    // as the game's own quantity-in-a-bucket sum (1.0.2.1 game+0xB1EF00) uses it: pushes; sub rsp, 0xF8; mov eax,
    // [global]; mov r14, rcx; mov rbx, r8; mov rsi, rdx; ... Build 1.0.2.1 game+0x2EB7360.
    {"inventory_for_each", "41 56 56 57 53 48 81 EC F8 00 00 00 8B 05 ? ? ? ? 49 89 CE 4C 89 C3 48 89 D6 4C 8D 44 24 2C 48 8D 4C 24 30 45 31 C9 4C 89 F2 41 89 00 E8", -1,
     "moneyGet (the stash and the bank as the game totals them)"},
    // item_lookup: an entry's item of one name and variant, item*(list, u16 count, name, variant), as that sum's
    // closure calls it: push rsi; push rdi; test dx, dx; je; movzx edx, dx; shl edx, 3; cmp r9d, 0xA1212100. Build
    // 1.0.2.1 game+0x2EB6CA0.
    {"item_lookup", "56 57 66 85 D2 74 6D 0F B7 D2 C1 E2 03 41 81 F9 00 21 21 A1 75 2D 4C 8D 0D ? ? ? ? 45 31 D2", -1,
     "moneyGet (the stash and the bank as the game totals them)"},
    // inventory_ready: whether an inventory can be read, int(id, storage), which the same sum asks first with the
    // inventory's +0x0C and +0x10: mov rax, rdx; test rdx, rdx; je; mov edx, ecx; mov rcx, rax; jmp; xor eax, eax;
    // ret. Build 1.0.2.1 game+0x129270.
    {"inventory_ready", "48 89 D0 48 85 D2 74 0A 89 CA 48 89 C1 E9 ? ? ? ? 31 C0 C3", -1, "moneyGet (the stash and the bank as the game totals them)"},
    // tc_vars: the global pointing at the time-cycle variables' table (24-byte rows: place, joaat name, default, ..., blend
    // kind at +0x14), read where the game applies a modifier's rows to this frame's values (build 1.0.2.1 game+0x52A9C70:
    // test ecx, ecx; jle; vmovss; mov rax, [table]; ...; lea r9, [manager]; ...; vmovss [r9 + r11*4 + 0x2480]: the
    // frame's values sit at manager + 0x2480, which the pattern holds). The global is build 1.0.2.1 game+0xAB7ED20.
    {"tc_vars", kTcApply, 20, "timecycleVarGet, timecycleVarSet"},
    // tc_manager: the time-cycle manager, from the same match; build 1.0.2.1 game+0xAB468C0.
    {"tc_manager", kTcApply, 32, "timecycleVarGet, timecycleVarSet"},
    // tc_push: lists a modifier for this frame, void(modifier, float strength, int priority or -1 for the modifier's
    // own); the game empties the list once it has applied it (build 1.0.2.1 game+0x52A9890): push rsi/rdi; sub rsp,
    // 0x38; vmovaps; vxorps; vucomiss; ja; mov eax, [rcx+0x48]; test al, 0x40 (off); jne; cmp r8d, -1; jne;
    // mov r8d, [rcx+0x50].
    {"tc_push", "56 57 48 83 EC 38 C5 F8 29 74 24 20 C5 F8 57 C0 C5 F8 2E C1 77 61 8B 41 48 A8 40 75 5A 41 83 F8 FF 75 04 44 8B 41 50", -1,
     "timecycleVarSet"},
    // new_array: the VM's array helper, array*(u32 length, u32 room, element type record), as the interpreter's case
    // 379 (a new array of a type) calls it: push rsi; sub rsp, 0x20; test edx, edx; mov esi, ecx; cmove edx, ecx;
    // mov rcx, r8; call (allocate); mov [rax+8], esi. Build 1.0.2.1 game+0xAEB590.
    {"new_array", "56 48 83 EC 20 85 D2 89 CE 0F 44 D1 4C 89 C1 E8 ? ? ? ? 89 70 08 48 83 C4 20 5E C3", -1, "itemAwardGrant"},
    // shop_catalog: the global pointing at the item database's loaded shop catalogue, read where the game answers
    // whether a shop offers an item (_0xD790C2F4B1F419C5's body, build 1.0.2.1 game+0x3E9B220: pushes; sub rsp, 0x20;
    // mov r14, [catalogue]; test; je; ...; movzx edx, word [r14+0x28]; mov esi, ecx; mov rcx, [r14+0x20]: the shops'
    // records and their count, which the pattern holds). The global is build 1.0.2.1 game+0xABB8E50.
    {"shop_catalog", "41 56 56 57 55 53 48 83 EC 20 4C 8B 35 ? ? ? ? 4D 85 F6 0F 84 ? ? ? ? 44 89 C5 41 89 D0 41 0F B7 56 28 89 CE 49 8B 4E 20", 13,
     "shopItemAdd, shopItemRemove, shopItems"},
    // entity_ref: an entity from its 16-byte script reference, entity*(const Entity*), as the bone natives resolve
    // their ped (GET_PED_BONE_INDEX's handler): push rsi; sub rsp, 0x20; call; test rax, rax; je; mov rsi, rax; mov rax,
    // [rax]; mov edx, 0x94821659 (the class it must be); call [rax+8]. Build 1.0.2.1 game+0x526E340.
    {"entity_ref", "56 48 83 EC 20 E8 ? ? ? ? 48 85 C0 74 1E 48 89 C6 48 8B 00 BA 59 16 82 94 48 89 F1 FF 50 08 84 C0 74 09 48 89 F0", -1,
     "pedBoneRotationSet"},
    // skeleton: an entity's skeleton, skeleton*(entity*), the default of the entity's vtable slot 0xA8: push rsi; sub
    // rsp, 0x20; mov rsi, rcx; call (the near helper +0x43); test; je; mov rcx, [rax+0x170]; mov rdx, [rax+0x1A0];
    // call; ...; mov rcx, [rsi+0xF0]. A copy of it elsewhere calls the helper from afar, so the near call is kept in the
    // pattern. Build 1.0.2.1 game+0x4E258A0.
    {"skeleton", "56 48 83 EC 20 48 89 CE E8 43 00 00 00 48 85 C0 74 1E 48 8B 88 70 01 00 00 48 8B 90 A0 01 00 00 E8 ? ? ? ? 48 85 C0 74 06 48 83 C4 20 5E C3 48 8B 8E F0 00 00 00", -1,
     "pedBoneRotationSet"},
    // pose_pass: builds a skeleton's pose from the animation's output once a frame, void(skeleton, output, places):
    // pushes; sub rsp, 0x128; six vmovaps; mov eax, [rcx+0x14] (the parts); ...; mov eax, [rcx+0x1D8]. Build 1.0.2.1
    // game+0x4DA5740.
    {"pose_pass", "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 28 01 00 00 C5 78 29 9C 24 10 01 00 00 C5 78 29 94 24 00 01 00 00 C5 78 29 8C 24 F0 00 00 00 C5 78 29 84 24 E0 00 00 00 C5 F8 29 BC 24 D0 00 00 00 C5 F8 29 B4 24 C0 00 00 00 8B 41 14 4C 89 44 24 68 48 89 94 24 80 00 00 00 48 89 44 24 60 48 85 C0 0F 84 ? ? ? ? 8B 81 D8 01 00 00", -1,
     "pedBoneRotationSet"},
    // pose_local: one bone's local pose from the output, void(out, output, places, bone record): movzx eax, word
    // [r8+2]; vpcmpeqd; and eax, 0x7FFF; vmovdqa xmm0, [rdx+rax*4]; ... (a missing value takes the record's default).
    // Build 1.0.2.1 game+0x4DA5A80.
    {"pose_local", "41 0F B7 40 02 C5 E1 76 DB 25 FF 7F 00 00 C5 F9 6F 04 82 41 0F B7 00 25 FF 7F 00 00 C5 F9 6F 0C 82 41 0F B7 40 04 C5 F9 76 E3 25 FF 7F 00 00", -1,
     "pedBoneRotationSet"},
    // txd_image: a UI picture from the texture dictionary store, image*(provider, use, dictionary name64, texture joaat,
    // rect*): pushes; sub rsp, 0x60; vmovaps; mov r11d, [bucket count]; mov esi, edx; mov rax, r8; xor edx, edx;
    // mov r10, [buckets]; div r11; ... cmp r10d, -1. Build 1.0.2.1 game+0x1A2FED0.
    {"txd_image", "41 56 56 57 55 53 48 83 EC 60 C5 F8 29 74 24 50 44 8B 1D ? ? ? ? 89 D6 4C 89 C0 31 D2 4C 8B 15 ? ? ? ? 49 F7 F3 45 8B 14 92 31 C0 41 83 FA FF", -1,
     "mapSpriteAdd, mapSpriteSwap, uiPictureSwap"},
    // ui_store_image: a UI picture from the loose UI store (ttdb_ui.ttpf), image*(self, args, name64 key, rect*):
    // pushes; sub rsp, 0x58; mov rdi, rcx; mov rcx, r8; mov r14, r9; mov rsi, r8; mov rbx, rdx; call (the key's entry);
    // test; je; movzx eax, word [rax+6]; mov rcx, [table]; shl eax, 4. Build 1.0.2.1 game+0x4037A10.
    {"ui_store_image", "41 56 56 57 53 48 83 EC 58 48 89 CF 4C 89 C1 4D 89 CE 4C 89 C6 48 89 D3 E8 ? ? ? ? 48 85 C0 74 60 0F B7 40 06 48 8B 0D ? ? ? ? C1 E0 04", -1,
     "uiPictureSwap"},
    // sprite_record: a map sprite's record by its joaat, record*(u32), a binary search of the blip data's sorted sprite
    // list (blip_data.zmt's first list: a record holds the texture dictionary's name64 and the texture's joaat). Found
    // through the call in its caller that keeps the record for a marker's icon (build 1.0.2.1 game+0x13017A0: push rsi/
    // rdi/rbx; sub rsp, 0x30; vbroadcastss; mov rsi, rcx; vmovlps [rcx+0x28]; mov [rcx+0x40], edx; mov ecx, edx; call).
    // The function is build 1.0.2.1 game+0x1CC3750 (vh-reach's research).
    {"sprite_record", "56 57 53 48 83 EC 30 C4 E2 79 18 05 ? ? ? ? 48 89 CE C5 F8 13 41 28 89 51 40 89 D1 E8 ? ? ? ? 48 89 46 20 48 85", 30,
     "mapSpriteAdd"},
    // plate_setup: the plate setup of a vehicle, uint8(this, a, context): the context's +0x848 is the entity; it gets the
    // entity's render object from the call at +0x8D (the typed-id lookup, by the id at entity+0x9C) and makes the plate
    // text at object+0x508 only when that is still zero (docs/research/plates.md). Build 1.0.2.1 game+0x1293F30: pushes
    // r15/r14/r12/rsi/rdi/rbp/rbx; sub rsp, 0xA0; vmovaps xmm7 and xmm6 out; xor eax, eax; test rdx, rdx; je; mov rsi, r8;
    // test r8, r8; je; cmp qword [rsi+0x848], 0; je; mov r8, rsi; mov rbx, rcx; call (the lookup's caller, +0x8D).
    {"plate_setup", "41 57 41 56 41 54 56 57 55 53 48 81 EC A0 00 00 00 C5 F8 29 BC 24 90 00 00 00 C5 F8 29 B4 24 80 00 00 00 31 C0 48 85 D2 0F 84 ? ? ? ? 4C 89 C6 4D 85 C0 0F 84 ? ? ? ? 48 83 BE 48 08 00 00 00 0F 84 ? ? ? ? 49 89 F0 48 89 CB E8 ? ? ? ? 84 C0 0F 84 ? ? ? ? 31", -1,
     "vehiclePlateGet, vehiclePlateSet"},
    // radio_manager: GET_NUM_UNLOCKED_RADIO_STATIONS's handler, mov rax, [rip] (the radio manager's slot); mov eax,
    // [rax+0x964]; ret. Build 1.0.2.1 game+0x4C08390, the slot game+0xAB5CDF8 (B13, work/b13-radio.md).
    {"radio_manager", "48 8B 05 ? ? ? ? 8B 80 64 09 00 00 C3", 3, "radioStationAdd"},
    // radio_build: where the game makes each station: mov ecx, 0x660; call (its allocator); mov r12, rax; test; je;
    // mov rcx, r12; mov rdx, r15; call (the station's constructor, object and record); movsxd rax, [rdi+0x840].
    // Build 1.0.2.1 in game+0x1984310.
    {"radio_build", "B9 60 06 00 00 E8 ? ? ? ? 49 89 C4 48 85 C0 74 ? 4C 89 E1 4C 89 FA E8 ? ? ? ? 48 63 87 40 08 00 00", -1,
     "radioStationAdd"},
    // radio_emitter: the player's radio from the manager, radio*(manager): push rsi; sub rsp, 0x20; mov rsi, rcx; mov
    // ecx, [rcx+0xFA0]; mov rdx, [rsi+0xFA8]; call. Build 1.0.2.1 game+0x4FD4560.
    {"radio_emitter", "56 48 83 EC 20 48 89 CE 8B 89 A0 0F 00 00 48 8B 96 A8 0F 00 00 E8", -1, "radioStationTune, radioStationNow"},
};

PatternResult g_found[P_COUNT];

bool readableRange(const uint8_t* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    for (const uint8_t* q = p; q < p + n; q = static_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize)
        if (!VirtualQuery(q, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
            return false;
    return true;
}

// Every match of BYTES in the executable sections of the image at BASE, at most 16.
std::vector<uint8_t*> matches(uint8_t* base, const char* bytes) {
    std::vector<int> pat;  // a byte, or -1 for "?"
    for (const char* s = bytes; *s;) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { pat.push_back(-1); s++; continue; }
        pat.push_back(static_cast<int>(strtoul(std::string(s, 2).c_str(), nullptr, 16)));
        s += 2;
    }
    // The longest run of fixed bytes is searched for; the rest is compared around it.
    size_t best = 0, bestLen = 0;
    for (size_t i = 0; i < pat.size();) {
        size_t j = i;
        while (j < pat.size() && pat[j] >= 0) j++;
        if (j - i > bestLen) best = i, bestLen = j - i;
        i = j == i ? i + 1 : j;
    }
    std::vector<uint8_t> anchor;
    for (size_t i = best; i < best + bestLen; i++) anchor.push_back(static_cast<uint8_t>(pat[i]));
    std::boyer_moore_horspool_searcher<std::vector<uint8_t>::iterator> find(anchor.begin(), anchor.end());

    std::vector<uint8_t*> out;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t *lo = base + sec->VirtualAddress, *hi = lo + sec->Misc.VirtualSize;
        if (!readableRange(lo, hi - lo)) {
            vhLog("patterns: section %.8s is not readable, not searched", reinterpret_cast<const char*>(sec->Name));
            continue;
        }
        for (uint8_t* p = lo; (p = std::search(p, hi, find)) != hi; p++) {
            uint8_t* m = p - best;
            if (m < lo || m + pat.size() > hi) continue;
            size_t k = 0;
            while (k < pat.size() && (pat[k] < 0 || m[k] == pat[k])) k++;
            if (k == pat.size()) out.push_back(m);
            if (out.size() == 16) return out;
        }
    }
    return out;
}

}  // namespace

void patternsResolve(uint8_t* base) {
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    uint8_t* end = base + nt->OptionalHeader.SizeOfImage;
    std::vector<uint8_t*> gc;  // kGcCheck's matches, searched once for both globals
    bool gcDone = false;
    for (int i = 0; i < P_COUNT; i++) {
        const Pattern& p = kPatterns[i];
        PatternResult& r = g_found[i];
        r = PatternResult{p.name, nullptr, 0};
        std::vector<uint8_t*> m;
        if (p.bytes == kGcCheck) {
            if (!gcDone) gc = matches(base, kGcCheck), gcDone = true;
            m = gc;
        } else {
            m = matches(base, p.bytes);
        }
        r.matches = static_cast<int>(m.size());
        if (m.size() == 1) {
            uint8_t* at = m[0];
            if (p.disp >= 0) {
                int32_t d;
                memcpy(&d, at + p.disp, 4);
                at = at + p.disp + 4 + d;
            }
            if (at >= base && at < end) r.at = at;
        }
        if (r.at)
            vhLog("pattern %s: game+0x%llX", p.name, static_cast<unsigned long long>(r.at - base));
        else
            vhLog("pattern %s: %s; off: %s", p.name,
                  r.matches == 1 ? "its target is outside the game image"
                  : r.matches   ? (std::to_string(r.matches) + (r.matches == 16 ? "+" : "") + " matches, not one").c_str()
                                : "not found",
                  p.uses);
    }
}

const PatternResult& pattern(EnginePattern p) { return g_found[p]; }

std::string patternNeed(std::initializer_list<EnginePattern> need) {
    std::string missing;
    for (EnginePattern p : need)
        if (!g_found[p].at) missing += std::string(missing.empty() ? "" : ", ") + kPatterns[p].name;
    return missing.empty() ? "" : "off: engine pattern " + missing + " not found in this game (see ViceHook.log)";
}

// "29 of 29 engine patterns resolved", or "27 of 29 engine patterns resolved; not found: young_space, old_space".
VH_API void* patternFind(const char* pattern, int* count) {
    if (count) *count = 0;
    uint8_t* base = gameBase();
    if (!pattern || !base) return nullptr;
    // Bytes as two hex digits, "?" or "??" for any byte, spaces between: checked here, as matches() trusts its input
    std::string norm;
    size_t fixed = 0;
    for (const char* s = pattern; *s;) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { norm += "? "; s += s[1] == '?' ? 2 : 1; continue; }
        if (!isxdigit(static_cast<unsigned char>(s[0])) || !isxdigit(static_cast<unsigned char>(s[1]))) return nullptr;
        norm += std::string(s, 2) + " ";
        s += 2;
        fixed++;
    }
    if (fixed < 4 || norm.size() > 3 * 256) return nullptr;  // at least 4 fixed bytes, at most 256 in all
    std::vector<uint8_t*> m = matches(base, norm.c_str());
    if (count) *count = static_cast<int>(m.size());
    return m.empty() ? nullptr : m.front();
}

VH_API int getPatterns(char* out, int cap) {
    int n = 0;
    std::string missing;
    for (int i = 0; i < P_COUNT; i++)
        if (g_found[i].at) n++;
        else missing += std::string(missing.empty() ? "" : ", ") + kPatterns[i].name;
    std::string s = std::to_string(n) + " of " + std::to_string(P_COUNT) + " engine patterns resolved";
    if (!missing.empty()) s += "; not found: " + missing;
    if (out && cap > 0) {
        size_t k = std::min<size_t>(s.size(), static_cast<size_t>(cap - 1));
        memcpy(out, s.data(), k);
        out[k] = 0;
    }
    return static_cast<int>(s.size());
}
