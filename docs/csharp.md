# C# scripts

`ViceHook.NET.asi` runs C# scripts on .NET 8. You write a `.cs` file, drop it in a folder, and it runs. There's
nothing to build: the plugin compiles each file when the game starts, and again whenever you save it.

## Set it up

1. Install the .NET 8 runtime (x64) from microsoft.com/net, if you don't have it. `dotnet --list-runtimes` shows
   what you have: you need a `Microsoft.NETCore.App 8.x` line.
2. Unzip `ViceHook-dotnet-<version>-x64.zip` into the mods folder, beside `ViceHook.dll`. That gives you
   `ViceHook.NET.asi` and a `dotnet\` folder.
3. Put your scripts in `mods\dotnet\scripts\`. To try one, copy `examples\SpawnCar.cs` there.
4. Start the game. `ViceHook.log` names each file as it compiles and starts:
   `ViceHook.NET: SpawnCar.cs: started SpawnCar`. Press F7 for a Banshee.

## A script

Every class that derives from `Script` is made once, and its `Tick` runs every frame:

```csharp
using ViceHook;

public class SpawnCar : Script
{
    public override void Tick()
    {
        if (!Game.IsKeyPressed(0x76)) return;  // F7
        var me = Game.Player;
        var car = World.CreateVehicle(new Model("banshee"), me.GetOffsetPosition(new Vector3(0, 5, 0)), me.Heading);
        Notification.Show(car == null ? "No car: see ViceHook.log" : "Here's a Banshee");
    }
}
```

- Each file is compiled on its own. A file with an error isn't started, and the others keep running. The log gives
  the file and line: `ViceHook.NET: Broken.cs(4,51): error CS1002: ; expected`.
- A script that throws in `Tick` is stopped, and the log has the exception with its file and line.
- Save a file while the game runs and it's compiled and started again within a second. `Stopped()` runs on the old
  one first.
- A `Tick` that takes over 5 s stops all the C# scripts until the plugins reload (Insert), so the game doesn't hang.

## What a script can use

| Call | What it does |
|---|---|
| `Function.Call(Hash.NAME, args...)`, `Function.Call<T>(Hash.NAME, args...)` | Any native ViceHook knows, by name. Arguments: `int`, `uint`, `long`, `ulong`, `float`, `bool`, `Entity`, `Vector3`, `string`, `Model`. Results: the same, plus `Ped` and `Vehicle` |
| `Game.Player` | The player's `Ped` |
| `Game.IsKeyDown(vk)`, `Game.IsKeyPressed(vk)` | A key held, or pressed this frame (a virtual-key code) |
| `World.CreateVehicle(model, at, heading)` | A new vehicle, or null. It takes a few frames |
| `new Model("banshee")` | A model by name, as the game keys it. `new Model(0x4892BE1F9E76DE37)` by key |
| `entity.Position`, `Heading`, `Exists`, `GetOffsetPosition(offset)`, `IsInvincible` | Any entity |
| `ped.CurrentVehicle` | The vehicle a ped is in, or null |
| `Log.Write(text)`, `Notification.Show(text)` | A line in `ViceHook.log`, a message on screen |

`Hash` lists all 6,829 natives in `natives.h`, by name without the namespace: `Hash.GET_ENTITY_COORDS`. `dotnet\ViceHook.NET.dll` and `ViceHook.NET.xml` give an editor the API: reference
the DLL in a project to get autocomplete.

## Limits

- Natives and `World` calls work only inside `Tick` (and a script's constructor). From another thread they throw.
- .NET can't be unloaded from a running game. A reload of the plugins stops and restarts the scripts, but .NET
  stays loaded.
- There's no `Wait` inside `Tick`: keep your own timer or a frame count, as the example's `F7` check does.
