using System.Runtime.InteropServices;
using System.Text;

namespace ViceHook;

/// <summary>A C# script: every class in dotnet\scripts\*.cs that derives from it is made once and its Tick runs every
/// frame. Natives and the World calls work only inside Tick.</summary>
public abstract class Script
{
    /// <summary>Runs once a frame.</summary>
    public virtual void Tick() { }

    /// <summary>Runs when the script stops: its file changed, or the plugins reload. Natives don't work here.</summary>
    public virtual void Stopped() { }
}

/// <summary>A position in the world, in metres.</summary>
public struct Vector3
{
    public float X, Y, Z;
    public Vector3(float x, float y, float z) { X = x; Y = y; Z = z; }
    public static Vector3 operator +(Vector3 a, Vector3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public override readonly string ToString() => $"{X:0.0} {Y:0.0} {Z:0.0}";
}

/// <summary>Any entity of the game: a ped, a vehicle or an object. A 16-byte script reference; all zero is none.</summary>
public class Entity
{
    public ulong A { get; }
    public ulong B { get; }
    public Entity(ulong a, ulong b) { A = a; B = b; }
    /// <summary>False for the empty reference.</summary>
    public bool IsValid => A != 0 || B != 0;
    public bool Exists => IsValid && Function.Call<bool>(Hash.DOES_ENTITY_EXIST, this);
    public Vector3 Position
    {
        get => Function.Call<Vector3>(Hash.GET_ENTITY_COORDS, this, false);
        set => Function.Call(Hash.SET_ENTITY_COORDS, this, value, false, false, false, false, -1.0f);
    }
    /// <summary>The way it faces, in degrees.</summary>
    public float Heading
    {
        get => Function.Call<float>(Hash.GET_ENTITY_HEADING, this);
        set => Function.Call(Hash.SET_ENTITY_HEADING, this, value);
    }
    /// <summary>A point relative to it: x to its right, y ahead, z up.</summary>
    public Vector3 GetOffsetPosition(Vector3 offset) =>
        Function.Call<Vector3>(Hash.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, this, offset);
    public bool IsInvincible { set => Function.Call(Hash.SET_ENTITY_INVINCIBLE, this, value); }
}

public class Ped : Entity
{
    public Ped(ulong a, ulong b) : base(a, b) { }
    /// <summary>The vehicle it is in or getting into, or null.</summary>
    public Vehicle? CurrentVehicle
    {
        get
        {
            var v = Function.Call<Entity>(Hash.GET_VEHICLE_PED_IS_USING, this, false);
            return v.IsValid ? new Vehicle(v.A, v.B) : null;
        }
    }
}

public class Vehicle : Entity
{
    public Vehicle(ulong a, ulong b) : base(a, b) { }
}

/// <summary>A model by the game's 64-bit key: new Model("banshee"), or a key from the spawn lists.</summary>
public readonly struct Model
{
    public ulong Key { get; }
    public Model(ulong key) { Key = key; }
    /// <summary>The key of a model name: the low 64 bits of MurmurHash3 x64 128 of the name, as the game makes it.</summary>
    public Model(string name) { Key = Murmur3Low64(Encoding.UTF8.GetBytes(name)); }
    public override string ToString() => $"0x{Key:X16}";

    static ulong Murmur3Low64(byte[] data)
    {
        const ulong c1 = 0x87c37b91114253d5, c2 = 0x4cf5ad432745937f;
        ulong h1 = 0, h2 = 0;
        int n = data.Length, blocks = n / 16;
        for (int i = 0; i < blocks; i++)
        {
            ulong k1 = BitConverter.ToUInt64(data, i * 16), k2 = BitConverter.ToUInt64(data, i * 16 + 8);
            k1 *= c1; k1 = ulong.RotateLeft(k1, 31); k1 *= c2; h1 ^= k1;
            h1 = ulong.RotateLeft(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
            k2 *= c2; k2 = ulong.RotateLeft(k2, 33); k2 *= c1; h2 ^= k2;
            h2 = ulong.RotateLeft(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
        }
        ulong t1 = 0, t2 = 0;
        int tail = blocks * 16, rest = n & 15;
        for (int i = rest - 1; i >= 8; i--) t2 = (t2 << 8) | data[tail + i];
        for (int i = Math.Min(rest, 8) - 1; i >= 0; i--) t1 = (t1 << 8) | data[tail + i];
        if (rest > 8) { t2 *= c2; t2 = ulong.RotateLeft(t2, 33); t2 *= c1; h2 ^= t2; }
        if (rest > 0) { t1 *= c1; t1 = ulong.RotateLeft(t1, 31); t1 *= c2; h1 ^= t1; }
        h1 ^= (ulong)n; h2 ^= (ulong)n;
        h1 += h2; h2 += h1;
        h1 = Mix(h1); h2 = Mix(h2);
        h1 += h2;
        return h1;
    }
    static ulong Mix(ulong k)
    {
        k ^= k >> 33; k *= 0xff51afd7ed558ccd; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53; k ^= k >> 33;
        return k;
    }
}

public static class Game
{
    /// <summary>The player's ped.</summary>
    public static Ped Player { get { var e = Function.Call<Entity>(Hash.PLAYER_PED_ID); return new Ped(e.A, e.B); } }
    /// <summary>True while the key (a virtual-key code, 0x41 is A) is held.</summary>
    public static unsafe bool IsKeyDown(int vk) => Host.Api->KeyDown(vk) != 0;
    /// <summary>True in the frame the key went down.</summary>
    public static unsafe bool IsKeyPressed(int vk) => Host.Api->KeyPressed(vk) != 0;
}

public static class World
{
    /// <summary>A new vehicle, or null when the game refused it (ViceHook.log says why). It takes a few frames.</summary>
    public static unsafe Vehicle? CreateVehicle(Model model, Vector3 at, float heading)
    {
        ulong* cells = stackalloc ulong[2];
        if (Host.Api->SpawnVehicle(model.Key, at.X, at.Y, at.Z, heading, cells) == 0) return null;
        return new Vehicle(cells[0], cells[1]);
    }
}

public static class Log
{
    /// <summary>A line in ViceHook.log, after "ViceHook.NET: ".</summary>
    public static unsafe void Write(string text)
    {
        fixed (byte* p = Utf8(text)) Host.Api->Log(p);
    }
    internal static byte[] Utf8(string s) => Encoding.UTF8.GetBytes(s + "\0");
}

public static class Notification
{
    /// <summary>A message in the corner of the screen for a few seconds.</summary>
    public static unsafe void Show(string text)
    {
        fixed (byte* p = Log.Utf8(text)) Host.Api->Notify(p);
    }
}

/// <summary>Calls a native: Function.Call(Hash.SET_CLOCK_TIME, 12, 0, 0, false), or Function.Call&lt;Vector3&gt;(...).
/// Arguments: int, uint, long, ulong, float, double, bool, Hash, Entity (and Ped, Vehicle), Vector3, string.</summary>
public static class Function
{
    public static void Call(Hash hash, params object[] args) => Raw((ulong)hash, args);
    public static T Call<T>(Hash hash, params object[] args) => Convert<T>(Raw((ulong)hash, args));
    public static T Call<T>(ulong hash, params object[] args) => Convert<T>(Raw(hash, args));

    static unsafe (ulong, ulong) Raw(ulong hash, object[] args)
    {
        Span<ulong> cells = stackalloc ulong[32];
        var strings = new List<IntPtr>();
        int n = 0;
        try
        {
            foreach (var a in args)
            {
                if (n > 30) throw new ArgumentException("a native takes at most 32 cells");
                switch (a)
                {
                    case Entity e: cells[n++] = e.A; cells[n++] = e.B; break;
                    case Vector3 v:
                        cells[n++] = (ulong)BitConverter.SingleToUInt32Bits(v.X) | (ulong)BitConverter.SingleToUInt32Bits(v.Y) << 32;
                        cells[n++] = BitConverter.SingleToUInt32Bits(v.Z);
                        break;
                    case bool b: cells[n++] = b ? 1UL : 0UL; break;
                    case float f: cells[n++] = BitConverter.SingleToUInt32Bits(f); break;
                    case double d: cells[n++] = BitConverter.SingleToUInt32Bits((float)d); break;
                    case int i: cells[n++] = (ulong)(long)i; break;
                    case uint u: cells[n++] = u; break;
                    case long l: cells[n++] = (ulong)l; break;
                    case ulong u: cells[n++] = u; break;
                    case Hash h: cells[n++] = (ulong)h; break;
                    case Model m: cells[n++] = m.Key; break;
                    case string s:
                        var p = Marshal.StringToCoTaskMemUTF8(s);
                        strings.Add(p);
                        cells[n++] = (ulong)p;
                        break;
                    default: throw new ArgumentException($"a native can't take a {a?.GetType().Name ?? "null"}");
                }
            }
            ulong* ret = stackalloc ulong[2];
            fixed (ulong* c = cells)
                if (Host.Api->Native(hash, c, n, ret) == 0)
                    throw new InvalidOperationException("natives work only inside a script's Tick");
            return (ret[0], ret[1]);
        }
        finally
        {
            foreach (var p in strings) Marshal.FreeCoTaskMem(p);
        }
    }

    static T Convert<T>((ulong a, ulong b) r)
    {
        object o = typeof(T) switch
        {
            var t when t == typeof(bool) => (r.a & 0xFF) != 0,
            var t when t == typeof(int) => (int)r.a,
            var t when t == typeof(uint) => (uint)r.a,
            var t when t == typeof(long) => (long)r.a,
            var t when t == typeof(ulong) => r.a,
            var t when t == typeof(float) => BitConverter.UInt32BitsToSingle((uint)r.a),
            var t when t == typeof(Vector3) => new Vector3(BitConverter.UInt32BitsToSingle((uint)r.a),
                BitConverter.UInt32BitsToSingle((uint)(r.a >> 32)), BitConverter.UInt32BitsToSingle((uint)r.b)),
            var t when t == typeof(Entity) => new Entity(r.a, r.b),
            var t when t == typeof(Ped) => new Ped(r.a, r.b),
            var t when t == typeof(Vehicle) => new Vehicle(r.a, r.b),
            _ => throw new ArgumentException($"a native can't return a {typeof(T).Name}"),
        };
        return (T)o;
    }
}
