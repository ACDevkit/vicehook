using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.Emit;
using Microsoft.CodeAnalysis.Text;

namespace ViceHook;

/// <summary>The table ViceHook.NET.asi hands over (dotnet/host.cpp's HostApi, the same layout).</summary>
[StructLayout(LayoutKind.Sequential)]
unsafe struct HostApi
{
    public uint Size;
    public delegate* unmanaged[Cdecl]<ulong, ulong*, int, ulong*, int> Native;
    public delegate* unmanaged[Cdecl]<byte*, void> Log;
    public delegate* unmanaged[Cdecl]<byte*, void> Notify;
    public delegate* unmanaged[Cdecl]<ulong, float, float, float, float, ulong*, int> SpawnVehicle;
    public delegate* unmanaged[Cdecl]<int, int> KeyDown;
    public delegate* unmanaged[Cdecl]<int, int> KeyPressed;
}

/// <summary>Compiles dotnet\scripts\*.cs, one assembly a file (a file with an error leaves the others running), and
/// runs the scripts' Tick. A file that changes is compiled and started again within a second.</summary>
public static unsafe class Host
{
    internal static HostApi* Api;
    static string scriptsDir = "";
    static readonly Dictionary<string, Loaded> files = new(StringComparer.OrdinalIgnoreCase);
    static long nextLook;

    // A script's own context, collectible so a changed file can replace it. ViceHook.NET is the copy already loaded
    // (it lives in the context .NET's host made for it, not the default one).
    sealed class ScriptContext : AssemblyLoadContext
    {
        public ScriptContext(string name) : base(name, isCollectible: true) { }
        protected override Assembly? Load(AssemblyName n) => n.Name == "ViceHook.NET" ? typeof(Script).Assembly : null;
    }

    sealed class Loaded
    {
        public DateTime Written;
        public AssemblyLoadContext? Context;
        public readonly List<Script> Scripts = new();
        public List<Type> ToMake = new();  // made in the next Tick, so their constructors can call natives
    }

    [UnmanagedCallersOnly]
    public static int Start(void* api, char* folder)
    {
        try
        {
            Api = (HostApi*)api;
            scriptsDir = Path.Combine(new string(folder), "scripts");
            files.Clear();
            Directory.CreateDirectory(scriptsDir);
            Look();  // the first compile is the slow one: here, before the ticks
            nextLook = Environment.TickCount64 + 1000;
            return 1;
        }
        catch (Exception e)
        {
            Log.Write("start failed: " + e);
            return 0;
        }
    }

    [UnmanagedCallersOnly]
    public static void Tick()
    {
        if (Environment.TickCount64 >= nextLook)
        {
            nextLook = Environment.TickCount64 + 1000;
            Look();
        }
        foreach (var (file, l) in files)
        {
            foreach (var t in l.ToMake)
            {
                try { l.Scripts.Add((Script)Activator.CreateInstance(t)!); }
                catch (Exception e) { Log.Write($"{file}: {t.Name} could not be made: {Inner(e)}"); }
            }
            if (l.ToMake.Count > 0) Log.Write($"{file}: started {string.Join(", ", l.Scripts.Select(s => s.GetType().Name))}");
            l.ToMake.Clear();
            foreach (var s in l.Scripts.ToArray())
            {
                try { s.Tick(); }
                catch (Exception e)
                {
                    Log.Write($"{file}: {s.GetType().Name}.Tick failed, so it is stopped: {Inner(e)}");
                    l.Scripts.Remove(s);
                }
            }
        }
    }

    [UnmanagedCallersOnly]
    public static void Stop()
    {
        foreach (var file in files.Keys.ToArray()) Unload(file);
        Log.Write("scripts stopped");
    }

    static Exception Inner(Exception e) => e is TargetInvocationException { InnerException: { } i } ? i : e;

    // New, changed and deleted files since the last look.
    static void Look()
    {
        var now = Directory.GetFiles(scriptsDir, "*.cs").ToDictionary(f => Path.GetFileName(f)!, File.GetLastWriteTimeUtc, StringComparer.OrdinalIgnoreCase);
        foreach (var gone in files.Keys.Where(f => !now.ContainsKey(f)).ToArray()) Unload(gone);
        foreach (var (file, written) in now)
        {
            if (files.TryGetValue(file, out var had) && had.Written == written) continue;
            if (had != null) Unload(file);
            files[file] = Load(file, written);
        }
    }

    static void Unload(string file)
    {
        if (!files.Remove(file, out var l)) return;
        foreach (var s in l.Scripts)
            try { s.Stopped(); } catch (Exception e) { Log.Write($"{file}: {s.GetType().Name}.Stopped failed: {Inner(e)}"); }
        l.Context?.Unload();
    }

    static List<MetadataReference>? references;
    static List<MetadataReference> References()
    {
        if (references != null) return references;
        var paths = ((string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES")!).Split(Path.PathSeparator).ToList();
        paths.Add(typeof(Script).Assembly.Location);
        return references = paths.Where(File.Exists).Select(p => (MetadataReference)MetadataReference.CreateFromFile(p)).ToList();
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static Loaded Load(string file, DateTime written)
    {
        var l = new Loaded { Written = written };
        string text;
        try { text = File.ReadAllText(Path.Combine(scriptsDir, file)); }
        catch (IOException e) { Log.Write($"{file}: can't be read ({e.Message})"); return l; }
        var tree = CSharpSyntaxTree.ParseText(SourceText.From(text, System.Text.Encoding.UTF8), new CSharpParseOptions(LanguageVersion.Latest), path: file);
        var name = "script_" + Path.GetFileNameWithoutExtension(file) + "_" + written.Ticks;
        var comp = CSharpCompilation.Create(name, new[] { tree }, References(),
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, optimizationLevel: OptimizationLevel.Debug,
                allowUnsafe: true, nullableContextOptions: NullableContextOptions.Enable));
        using var dll = new MemoryStream();
        using var pdb = new MemoryStream();
        var result = comp.Emit(dll, pdb, options: new EmitOptions(debugInformationFormat: DebugInformationFormat.PortablePdb));
        var errors = result.Diagnostics.Where(d => d.Severity == DiagnosticSeverity.Error).ToList();
        if (!result.Success)
        {
            // "hello.cs(3,5): error CS1002: ; expected": the file and the line, as Visual Studio shows them
            foreach (var d in errors.Take(10)) Log.Write(d.ToString());
            Log.Write($"{file}: not started ({errors.Count} error{(errors.Count == 1 ? "" : "s")})");
            return l;
        }
        dll.Position = pdb.Position = 0;
        l.Context = new ScriptContext(name);
        var asm = l.Context.LoadFromStream(dll, pdb);
        l.ToMake = asm.GetTypes().Where(t => t.IsSubclassOf(typeof(Script)) && !t.IsAbstract).ToList();
        Log.Write($"{file}: compiled, {l.ToMake.Count} script{(l.ToMake.Count == 1 ? "" : "s")}");
        return l;
    }
}
