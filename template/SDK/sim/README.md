# vhsim, the plugin simulator

vhsim runs a ViceHook plugin with no game. It loads your `.asi` against a stand-in `ViceHook.dll`, runs its scripts, and writes down every native it calls by name. You can pick menu items, press keys, say what a native gives back, and check what the plugin did. It runs in CI, so a plugin gets tested on every push.

## Run it

1. Build your plugin. The C++ template builds vhsim too, into `build/vhsim`. In another CMake project, add `add_subdirectory(SDK/sim)`.
2. Run the plugin and look at what it did:

   ```
   build\vhsim\vhsim.exe build\Release\MyPlugin.asi --select "My plugin/Heal me"
   ```

   ```
     menu: page 1 "My plugin"
     menu: item "My plugin/Heal me"
     select "My plugin/Heal me"
     native PLAYER::PLAYER_PED_ID()
     native ENTITY::GET_ENTITY_MAX_HEALTH(0, 0, 0)
     native ENTITY::SET_ENTITY_HEALTH(0, 0, 0, 0, 0, 0, 0)
     toast: My plugin: healed
   PASS: 0 of 0
   ```

3. Give the natives values and check the result:

   ```
   build\vhsim\vhsim.exe build\Release\MyPlugin.asi --result PLAYER_PED_ID=7 --result GET_ENTITY_MAX_HEALTH=200 ^
     --select "My plugin/Heal me" --expect "native ENTITY::SET_ENTITY_HEALTH(7, 0, 200," --expect "toast: My plugin: healed"
   ```

   It exits 0 when every `--expect` matched a line, 1 when one didn't, and 2 for a bad command line or a plugin that didn't load.

## Options

The steps run in the order you give them. The plugin's scripts run 3 ticks (33 ms each) after it loads.

- `--ticks N` runs the scripts N more ticks. A `WAIT(1000)` takes about 30 ticks.
- `--select "PAGE/ITEM"` uses a menu item, as the player would. A toggle flips first. Then 1 tick runs.
- `--key F7` presses a key for the keyboard handlers: down, 1 tick, up. It also takes a letter or a VK number like `0x76`.
- `--result NATIVE=V[,V...]` sets what a native gives back, up to 8 cells. NATIVE is `NS::NAME`, `NAME` or a `0x` hash. A value with a dot is a float. These apply from the start, wherever they are on the line.
- `--expect TEXT` passes when some line holds TEXT. `--expect-not TEXT` passes when none does.
- `--quiet` leaves out the transcript and prints only the checks.

## What the lines mean

- `native NS::NAME(a, b, ...)`: a native call. Each argument cell is a 64-bit integer, so a float shows as its bits. An entity handle is 2 cells, so `PLAYER_PED_ID=7` comes back as `(7, 0, ...)`.
- `menu: page N "T"` and `menu: item "T/L"`: menu pages and items the plugin added.
- `toast: `, `log: ` and `text: `: showNotification, logLine and drawText.
- `select ...` and `key N`: your own steps.
- `called NAME`: any other ViceHook export. It does nothing and gives back 0.

## Limits

- Natives you don't set give back zeros. The game's logic is not there, so a test checks what the plugin asks for, not what the game would do.
- Every export other than scripts, natives, keys, menus, notifications, logs and drawText is a stub. getHookVersion says the newest version.
- One plugin per run, x64 Windows only.
