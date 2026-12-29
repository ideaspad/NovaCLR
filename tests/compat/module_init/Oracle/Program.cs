using System.Buffers.Binary;
using System.Diagnostics;
using System.Globalization;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 2 || Environment.Version.Major != 10)
    throw new ArgumentException("Expected healthy and failing .NET 10 modules");

byte[] healthy = File.ReadAllBytes(args[0]);
byte[] broken = File.ReadAllBytes(args[1]);
Assembly[] assemblies = [Assembly.Load(healthy), Assembly.Load(healthy),
                         Assembly.Load(broken), Assembly.Load(broken)];
var entries = assemblies.Select(a => a.GetType("Entry", true)!).ToArray();
if (assemblies.Distinct().Count() != 4 || assemblies.Select(a => a.FullName).Distinct().Count() != 1)
    throw new InvalidDataException("Expected four separate loads of equal assembly identities");
foreach (var image in assemblies)
{
    var module = image.ManifestModule;
    var initializer = module.ResolveMethod(0x06000001)!;
    byte[] il = initializer.GetMethodBody()!.GetILAsByteArray()!;
    string Target(int start) => module.ResolveMethod(BinaryPrimitives.ReadInt32LittleEndian(
        il.AsSpan(start + 1)))!.Name;
    if (initializer.Name != ".cctor" || initializer.DeclaringType != null ||
        il.Length != 11 || il[0] != 0x28 || il[5] != 0x28 || il[10] != 0x2a ||
        Target(0) != "Init" || Target(5) != "Complete")
        throw new InvalidDataException($"Unexpected module initializer {Convert.ToHexString(il)}");
    var plain = image.GetType("Entry")!.GetMethod("Plain")!;
    if (Convert.ToHexString(plain.GetMethodBody()!.GetILAsByteArray()!) != "02195A17582A")
        throw new InvalidDataException("Expected field-free Plain");
    try
    {
        plain.Invoke(null, []);
        throw new InvalidDataException("Expected parameter count rejection");
    }
    catch (TargetParameterCountException)
    {
        // The bad invocation must be rejected before module execution.
    }
}

using var trace = new StreamWriter("modules.txt");
int calls = 0, rows = 0, failures = 0;
void Run(int index, string name, int[] inputs, params int[] expected)
{
    var method = entries[index].GetMethod(name)!;
    string prefix = $"{index} {name} {inputs.Length} {string.Join(' ', inputs)}";
    int row = 0;
    var values = new List<int>();
    try
    {
        foreach (var input in inputs)
        {
            values.Add((int)method.Invoke(null, [input])!);
            ++row;
        }
        if (index >= 2 || !values.SequenceEqual(expected))
            throw new InvalidDataException($"{prefix} returned {string.Join(' ', values)}");
        trace.WriteLine($"{prefix} 0 {string.Join(' ', values)}");
    }
    catch (Exception error) when (index >= 2 && row == 0 && error.GetBaseException() is DivideByZeroException)
    {
        var wrapped = (error as TargetInvocationException)?.InnerException ?? error;
        var fault = new StackTrace(error.GetBaseException()).GetFrame(0)!.GetMethod()!;
        byte[] il = fault.GetMethodBody()!.GetILAsByteArray()!;
        int offset = il.Length - 2;
        if (wrapped is not TypeInitializationException { TypeName: "<Module>", InnerException: DivideByZeroException }
            || fault.Module != method.Module || fault.DeclaringType?.Name != "Bootstrap" ||
            fault.Name != "Divide" || offset < 0 || il[offset] != 0x5b || il[^1] != 0x2a)
            throw;
        trace.WriteLine($"{prefix} 6 0x{fault.MetadataToken:X8} IL_{offset:X4}");
        ++failures;
    }
    ++calls;
    rows += inputs.Length;
}

Run(0, "Plain", [7], 22);
Run(2, "Plain", [7]);
Run(0, "History", [0], 11234);
Run(0, "Add", [3, 4, -1], 33, 37, 36);
Run(1, "Plain", [-1, 0, 3], -2, 1, 10);
Run(3, "Plain", [-1, 0, 3]);
Run(1, "Add", [0], 30);
Run(2, "Add", [0, 1, 2]);
Run(0, "Add", [0], 36);
Run(1, "Add", [-30, 0, 8], 0, 0, 8);
Run(3, "History", [0]);
Run(0, "Add", [-36], 0);
Run(0, "Plain", [-1], -2);
Run(2, "Plain", [2]);
Run(3, "Plain", [5]);
Run(0, "Add", [0], 0);
Run(1, "Add", [0], 8);
Run(0, "History", [0, 1, 2], 11234, 11235, 11236);
Run(1, "History", [0], 11234);
Console.WriteLine($"{Environment.Version} calls={calls} rows={rows} failures={failures}");
