# vh: make, test, package and deploy a mod

`vh` is a command-line tool in the ViceHook release zip (`vh.bat`, which runs `vh.ps1`). It makes a new mod from
ViceHook's templates, runs its tests, packs it the way `install.bat -Mod` installs it, and puts it in a mods folder.

1. Make a mod. Pick the kind: `lua`, `cpp`, `rust`, `js` or `cs`.

       vh new lua "My Mod"

   That makes `my-mod\` here, from the Lua template, with its id and name set. `-Dir FOLDER` makes it somewhere else.
2. Test it. Run this in the mod's folder, or give the folder.

       vh test my-mod

   A Lua mod runs its own tests against the stand-in game. That needs Lua 5.4 on PATH, or `-Lua path\to\lua.exe`. A
   C++ mod builds with CMake and a Rust one with cargo. A `.js` script gets a syntax check with Node. C# scripts are
   compiled when the game starts, so there's nothing to check offline.
3. Package it.

       vh package my-mod

   That makes `my-mod\dist\<id>-<version>.zip`, a package with `vicemod.json` that `install.bat -Mod` takes. A Lua
   mod's id and version come from its `mod\manifest.ini`. A C++ or Rust mod uses its folder's name and 1.0.0. A `.js`
   or `.cs` script isn't packaged.
4. Deploy it to the game you test with.

       vh deploy my-mod -Mods "C:\path\to\mods"

   It packages the mod first, then puts the plugin beside `ViceHook.dll` and a Lua mod in `scripts\<id>\`. A `.js`
   script goes in `js\` and a `.cs` one in `dotnet\scripts\`. It writes only to the folder you give, and that folder
   must have `ViceHook.dll`. To install into every game on the PC, use `install.bat -Mod <zip>` instead.
5. Check your games: `vh doctor` runs `install.bat -Doctor`, which says what's wrong in each mods folder it finds.

## Testing a mod on GitHub

A mod's own repository can run `vh test` on every push with ViceHook's action. It works on Linux and Windows, and on
Linux it installs Lua 5.4 for a Lua mod.

    jobs:
      test:
        runs-on: ubuntu-24.04
        steps:
          - uses: actions/checkout@v4
          - uses: 0x000NULL/vicehook/.github/actions/test-mod@v0.21.0
            with:
              path: .

`path` is the mod's folder in your repository, and `lua` can name a Lua 5.4 to use.

## Limits

`vh` needs Windows PowerShell 5.1 or PowerShell 7. A C++ mod needs Visual Studio 2022 and CMake, and a Rust one
needs Rust and Git. `deploy` refuses a package with `data\` files: those need `install.bat -Mod`, which has vicerpf
rebuild the game's archives.
