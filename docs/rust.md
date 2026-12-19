# Rust, C and Zig plugins

ViceHook's SDK is one plain C header, `main.h`, so any language that reads C can make a plugin. Rust has a crate for
it, and there are worked examples in C and Zig.

## Rust

`sdk/rust/vicehook` is the `vicehook` crate. It has two layers:

- `vicehook::sys`: every export of ViceHook.dll, as `main.h` declares it. It's made from `sdk/abi/exports.txt` by
  `tools/rustsys.py`, so no layout is copied by hand. Each one is `unsafe`.
- The rest: `vicehook::plugin!` for the entry point, `vicehook::natives` (every native, typed, made from `natives.h`),
  `wait`, `log`, `notify`, `draw_text`, `spawn_vehicle`, `model_key`, `key_down` and `key_pressed`.

ViceHook.dll is linked by name (`raw-dylib`), so you don't need `ViceHook.lib`.

1. Click "Use this template" on [vicehook-rust-template](https://github.com/0x000NULL/vicehook-rust-template), or
   copy `template-rust`. Rename the package in its `Cargo.toml`. It gets the `vicehook` crate from this repository.
2. Run `.\build.ps1`. It runs `cargo build --release` and names the DLL `target\release\my-plugin.asi`.
3. Put the `.asi` in the mods folder beside `ViceHook.dll` and start the game. The template's F7 puts a Banshee in
   front of you.

```rust
use vicehook::natives::{ENTITY, PLAYER};

vicehook::plugin!(main);

fn main() {
    loop {
        if vicehook::key_pressed(0x76) {  // F7
            let me = PLAYER::PLAYER_PED_ID();
            let at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, vicehook::Vector3::new(0.0, 5.0, 0.0));
            vicehook::spawn_vehicle("banshee", at, ENTITY::GET_ENTITY_HEADING(me));
        }
        vicehook::wait(0);
    }
}
```

`main` runs on the game's script fiber, so natives work there. It must not return: loop with `vicehook::wait`. A panic
in it is caught and logged, and that script stops.

## C

`examples/c/spawn-car.c` is the same plugin in C11 with only `main.h`. `natives.h` is C++, so the C example calls
natives by id with `nativeInit`, `nativePush64` and `nativeCall`. CMake builds it as `spawn-car-c.asi`.

## Zig

`examples/zig/spawn-car.zig` is the same plugin in Zig 0.17.1. Zig 0.17 has no `@cImport`, so `zig translate-c` turns
`main.h` into `main.zig` first. The commands are at the top of the file. One thing to know: in C, `main.h`'s
`void (*main)()` has no prototype, so Zig sees `scriptRegister`'s function as variadic. The example casts it with
`@ptrCast`.
