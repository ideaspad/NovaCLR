using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;
using System.Runtime.InteropServices;
using System.Buffers.Binary;

// Inspect only our own fixed Release fixtures. This is not a general CLI reader.
static Observation Observe(string name, string path)
{
    using var file = File.OpenRead(path);
    using var pe = new PEReader(file);
    var md = pe.GetMetadataReader();
    var methods = md.MethodDefinitions.ToDictionary(h => md.GetString(md.GetMethodDefinition(h).Name));
    var damage = methods["Damage"];
    var def = md.GetMethodDefinition(damage);
    var il = pe.GetMethodBody(def.RelativeVirtualAddress).GetILBytes()!;
    // ldarg.0, ldc.i4.2/3, mul, call MethodDef, ret
    if (il.Length != 9 || il[0] != 2 || il[1] is not (0x18 or 0x19) ||
        il[2] != 0x5a || il[3] != 0x28 || il[8] != 0x2a)
        throw new InvalidDataException("Unrecognized Damage IL. Review the compiler output.");
    int targetToken = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(4, 4));
    var target = md.GetMethodDefinition((MethodDefinitionHandle)MetadataTokens.EntityHandle(targetToken));
    string callee = md.GetString(target.Name);
    var context = new AssemblyLoadContext(name, isCollectible: true);
    try
    {
        var tick = context.LoadFromAssemblyPath(Path.GetFullPath(path)).GetType("Rules")!
            .GetMethod("Tick")!.CreateDelegate<Func<int, int>>();
        for (int p = -500; p <= 500; p++)
        {
            int expected = name switch
            {
                "MULTIPLY" => 3 * p - 2,
                "REBIND" => 2 * p + 8,
                _ => 2 * p - 2
            };
            if (tick(p) != expected) throw new InvalidDataException($"{name}: input {p}");
        }
        var result = new Observation(MetadataTokens.GetToken(damage), Convert.ToHexString(il), callee, tick(10));
        Console.WriteLine($"{name,-9} 0x{result.Token:X8} {result.Bytes} {callee,-5} {result.Value}");
        return result;
    }
    finally { context.Unload(); }
}

Console.WriteLine(RuntimeInformation.FrameworkDescription);
if (args.Length != 4) throw new ArgumentException("Expected BASE MOVE MULTIPLY REBIND DLL paths");
var a = Observe("BASE", args[0]);
var b = Observe("MOVE", args[1]);
var c = Observe("MULTIPLY", args[2]);
var d = Observe("REBIND", args[3]);
if (a.Token == b.Token || a.Bytes == b.Bytes || a.Target != b.Target ||
    a.Token != c.Token || a.Bytes == c.Bytes || a.Target != c.Target ||
    a.Token != d.Token || a.Bytes != d.Bytes || a.Target == d.Target)
    throw new InvalidDataException("Unexpected identity or binding relationship");
Console.WriteLine("PASS: four isolated Microsoft .NET loads, 1001 inputs each");
record Observation(int Token, string Bytes, string Target, int Value);
