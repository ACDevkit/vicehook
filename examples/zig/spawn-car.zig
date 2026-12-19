// A ViceHook plugin in Zig: F7 puts a Banshee 5 m in front of you. main.h comes in through zig translate-c, so no
// layout is copied by hand. Build (Zig 0.17.1; build\Release has ViceHook.lib), from the repository's folder:
//   zig translate-c -target x86_64-windows-gnu -lc sdk/inc/main.h > examples/zig/main.zig
//   zig build-lib -dynamic -O ReleaseSafe -target x86_64-windows-gnu -lc -L build/Release -lViceHook
//       examples/zig/spawn-car.zig --name spawn-car-zig
// then rename spawn-car-zig.dll to spawn-car-zig.asi.
const std = @import("std");
const vh = @import("main.zig");

const F7 = 0x76;
var pressed = std.atomic.Value(bool).init(false);

fn onKey(key: vh.DWORD, _: vh.WORD, _: vh.BYTE, _: vh.BOOL, _: vh.BOOL, was_down: vh.BOOL, is_up: vh.BOOL) callconv(.c) void {
    if (key == F7 and is_up == 0 and was_down == 0) pressed.store(true, .monotonic);
}

fn call(id: u64, cells: []const u64) [2]u64 {
    vh.nativeInit(id);
    for (cells) |c| vh.nativePush64(c);
    const r = vh.nativeCall();
    return .{ r[0], r[1] };
}

fn scriptMain() callconv(.c) void {
    vh.logLine("spawn-car (Zig): started, F7 for a Banshee");
    while (true) {
        if (pressed.swap(false, .monotonic)) {
            const me = call(0x6471F11FF69D8A77, &.{}); // PLAYER::PLAYER_PED_ID
            const ahead: u64 = @as(u64, @as(u32, @bitCast(@as(f32, 5.0)))) << 32; // x 0, y 5
            const at = call(0x4F1ED7B7E7660CD7, &.{ me[0], me[1], ahead, 0 }); // GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS
            const heading: f32 = @bitCast(@as(u32, @truncate(call(0x91D0AAF83DCF226A, &.{ me[0], me[1] })[0]))); // GET_ENTITY_HEADING
            var pos: vh.Vector3 = undefined;
            @memcpy(std.mem.asBytes(&pos), std.mem.sliceAsBytes(&at));
            var car: vh.Vehicle = undefined;
            // banshee's model key (menu/spawnlist.h)
            const ok = vh.spawnVehicle(0x4892BE1F9E76DE37, pos, heading, &car) != 0;
            if (ok) {
                var line: [96]u8 = undefined;
                const text = std.fmt.bufPrint(&line, "spawn-car (Zig): a banshee at {d:.1} {d:.1} {d:.1}\x00", .{ pos.x, pos.y, pos.z }) catch unreachable; // fits: 96 bytes
                vh.logLine(text.ptr);
            }
            vh.showNotification(if (ok) "Here's a Banshee" else "No car: see ViceHook.log");
        }
        vh.scriptWait(0);
    }
}

pub export fn DllMain(module: vh.HMODULE, reason: vh.DWORD, _: ?*anyopaque) callconv(.winapi) vh.BOOL {
    switch (reason) {
        1 => {
            vh.scriptRegister(module, @ptrCast(&scriptMain)); // main.h's void (*main)() is unprototyped in C
            vh.keyboardHandlerRegister(onKey);
        },
        0 => {
            vh.keyboardHandlerUnregister(onKey);
            vh.scriptUnregister(module);
        },
        else => {},
    }
    return 1;
}
