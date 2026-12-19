// A C# script for ViceHook.NET.asi: F7 puts a Banshee 5 m in front of you. Copy it to mods\dotnet\scripts\.
using ViceHook;

public class SpawnCar : Script
{
    const int F7 = 0x76;

    public override void Tick()
    {
        if (!Game.IsKeyPressed(F7)) return;
        var me = Game.Player;
        var car = World.CreateVehicle(new Model("banshee"), me.GetOffsetPosition(new Vector3(0, 5, 0)), me.Heading);
        if (car == null)
        {
            Notification.Show("No car: see ViceHook.log");
            return;
        }
        Notification.Show("Here's a Banshee");
        Log.Write($"SpawnCar: a banshee at {car.Position}, it exists: {car.Exists}");
    }
}
