# PhoneApp: an app of your own on the in-game phone

A tile on the phone's home screen that you scroll to and open like any other app, with its own screen and name.
It is two halves that go together:

| Half | What it does | How it gets into the game |
|---|---|---|
| `src/plugin.cpp` | Adds the tile (`phoneAppAdd`) and tells the UI when it has focus | A ViceHook plugin, `PhoneApp.asi` in the mods folder |
| `tools/make_mod.py` | Makes selecting the tile open a screen, and shows a name under it | A UI mod, built from your own game files and loaded by [vicerpf](https://github.com/0x000NULL/vicerpf)'s mod loader |

ViceHook works on the running game; it does not replace game files. The game reads its UI layouts itself, so that
half is a mod. Without it the tile is still there and takes focus, but has no name and opens nothing.

Tested in game on Xbox Series 1.0.2.1 under VODKA. `make_mod.py` stops with a message when the stock files are not
as it expects (another game build).

## Build the plugin

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Copy `build\Release\PhoneApp.asi` to the mods folder. It needs a ViceHook with `phoneAppAdd` and `nativeWatch`
(0.10.0 or newer).

## Build the mod

With vicerpf (`vicerpf` below; `G` is the game folder):

```
vicerpf convert G\data.rpf\7586dd004de05e68.rpf\9645f8a2a96c09f2.zmt -o ui
vicerpf convert G\data.rpf\7586dd004de05e68.rpf\f1a2138fa194fa06.zmt -o ui
vicerpf convert G\data.rpf\7586dd004de05e68.rpf\a7e0bb0b4392d007.zmt -o ui
python tools\make_mod.py ui mod
vicerpf mod check G mod
vicerpf mod pack  G mod -o packed
```

Copy `packed\data.rpf` to `rpf\data.rpf` in the mods folder, with the game closed, and have vicerpf's mod loader
(`vicerpf_mods.dll`) there too. `vicerpf mod install` does both; see vicerpf's documentation.

### As one package

Both halves in one zip, with a small Lua page (`lua`) that says what they do, which `install.bat -Mod` installs (see [docs/PACKAGE.md](../../docs/PACKAGE.md)). The mod
folder needs vicerpf's manifest first. The zip holds the layouts made from your game files, so keep it to yourself.

```
vicerpf mod init mod --name phone-app-example --game G
powershell -ExecutionPolicy Bypass -File ..\..\tools\vicemod.ps1 -Manifest vicemod.json -Asi build\Release\PhoneApp.asi -Scripts lua -Data mod -Out phone-app-example-1.0.0.zip
..\..\installer\install.bat -Mod phone-app-example-1.0.0.zip -GameDir G
```

**Back up the game folder first**, or at least `data.rpf` and `data\ttdb\ui\ttdb_ui.ttpf`, before `vicerpf mod install` or
`mod live`: both write beside the game, and `mod live` writes into archives the running game has open.

The script ships nothing of the game's: it reads the three stock layouts and writes them back with these additions.

- **The phone's flow** (`9645f8a2…`): a new state `app_example` and a link `to_app_example` from the home screen
  to it. The state hosts `phone/app_sandbox`, a test app the game ships and never opens.
- **The home screen** (`f1a2138f…`): a second "accept" hotkey that follows `to_app_example`, enabled only while the
  plugin's `focus` value is true; and a copy of the game's name pill with the text "Example", shown by the same
  value. The game's own pill names only the game's apps.
- **The screen** (`a7e0bb0b…`): a fixed title, and Back as the flow link `exit_app` to the home screen.

## How the halves talk

- The game reports focus on the `CELLPHONE` script event channel. The plugin reads the phone script's own
  `EVENTS_UI_PEEK_MESSAGE` calls with `nativeWatch` (it never peeks or pops itself: that would take events from the
  game) and remembers the id of the focused item. Closing the phone sends `ITEM_SELECTED` with `TEMP_EXIT_SCREEN`
  and no focus event, so the plugin forgets the focus then (going back from an app sends it too, then focus again).
- The plugin publishes one bool with the `DATABINDING` natives, `ScriptDatastoreRoot.examplephoneapp.focus`. A UI
  layout can bind any property to such a value: here a hotkey's `Enabled` and the pill's `Visible`. Ints and floats
  work the same way, which is how a screen shows live data. Names are hashed as written (joaat without lower-casing),
  so keep them lower-case on both sides.
- The flow link is followed by the UI itself. The phone script is not involved, and does not know the app is open.

## Changing it while the game runs

`vicerpf mod live G mod` (started with the game closed) packs the mod, then writes later edits of the mod folder
into the archive the running game has open. What the game picks up, as tested:

| Edit | Seen by the running game |
|---|---|
| The app's screen: colours, sizes, text | Yes, the next time the app opens |
| The app's screen: elements added or removed | Yes, the next time the app opens |
| The home screen (the name pill's text) | No, not even after the phone is reopened |
| An icon the phone has not shown yet this session | Yes |
| An icon the phone has already shown | No |

- The game reads an app's screen again each time the app opens; the home screen and the phone's flow are read once.
  So a name that must change comes from the plugin as data, not from the layout's text.
- An edit goes through only when the converted file keeps its exact size: the size is in the archive's table of
  contents, which the game reads at start. `mod live` says by how many bytes an edit is off.
- To leave room, pack the screen with filler and fit each later layout by changing the filler's length. Underscores
  appended to an element's `<Name>` work: a screen packed with 400,000 of them (542 KB against 142 KB) loaded
  normally, and was then swapped for a layout twice the original's size and for one a third of it.
- A file cannot be added while the game runs (the mod loader lists the mods once), so screens for later use have to
  be in the mod from the start, padded.

## Things that bit us

- A screen opened this way must not send the script events `EXIT` or `ACCEPT`: `EXIT` closes the whole phone, and
  after `ACCEPT` the phone opens no app until the game restarts. Give your own buttons your own parameter names.
- The name pill is switched by the plugin one frame after the focus event, so it appears a moment later than the
  game's own.
- The tile's icon is the name64 of a tiled texture's name. The example uses `APP_ICON_DEFAULT`, a grey placeholder
  in `data\ttdb\ui\ttdb_ui.ttpf`. For your own icon, replace a 128 x 128 texture there with a vicerpf mod
  (`mod\data\ttdb\ui\ttdb_ui.ttpf\app_icon_default.png`); vicerpf cannot add a texture, only replace one.
- Not tried: a plugin reload with the app added (the published value is created again), and more than one app,
  several padded screens at once, and an edit of a screen while it is on screen.

MIT, as the rest of the repository.
