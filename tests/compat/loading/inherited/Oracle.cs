using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Runtime.Loader;

if (Environment.Version.Major != 10 || args.Length != 1)
    throw new ArgumentException("Expected .NET 10 and the project tree.");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;

var context = new AssemblyLoadContext("Inherited", isCollectible: true);
string Source(string project, string name) =>
    Path.Combine(args[0], project, "bin", "Release", "net10.0", name + ".dll");

Assembly Load(string project, string name, AssemblyLoadContext? into = null)
{
    using var stream = File.OpenRead(Source(project, name));
    return (into ?? context).LoadFromStream(stream);
}

var neighbor = Load("Neighbor", "Neighbor");
var outside = Load("Outside", "Outside");
var target = Load("Target", "InheritedTarget");
var caller = Load("Caller", "Caller");
string? contract = AssemblyName.GetAssemblyName(Source("Contract", "InheritedTarget")).FullName;
if (contract != target.FullName || caller.GetReferencedAssemblies().Count(a => a.FullName == contract) != 1)
    throw new InvalidDataException("The compile-time and loaded target identities must match.");

var entry = caller.GetType("Entry", true)!;
var derived = target.GetType("Sample.Derived", true)!;
var closed = target.GetType("Sample.Closed`1", true)!.MakeGenericType(typeof(int));
var reordered = target.GetType("Sample.Projected`2", true)!.MakeGenericType(typeof(uint), typeof(int));
var projected = target.GetType("Sample.ProjectBase`1", true)!.MakeGenericType(typeof(int));
var parent = target.GetType("Sample.Base", true)!;
var realBase = outside.GetType("Sample.OutsideBase", true)!;
var child = target.GetType("Sample.StaticChild", true)!;
var decoy = neighbor.GetType("Sample.OutsideBase", true)!;
var step = realBase.GetMethod("OtherStep")!;
if (parent.MetadataToken != realBase.MetadataToken || realBase.MetadataToken != decoy.MetadataToken ||
    parent.GetMethod("Step")!.MetadataToken != step.MetadataToken ||
    step.MetadataToken != decoy.GetMethod("OtherStep")!.MetadataToken ||
    new[] { parent, realBase, decoy }.Select(t => t.Module.ModuleVersionId).Distinct().Count() != 3 ||
    step.CreateDelegate<Func<int, int>>()(17) == decoy.GetMethod("OtherStep")!.CreateDelegate<Func<int, int>>()(17))
    throw new InvalidDataException("Expected colliding RIDs and distinct implementations.");

var cases = new (string Wrapper, Type Start, Type? Owner, string Outcome)[]
{
    ("Plain", derived, parent, "ok"),
    ("Generic", derived, parent, "ok"),
    ("ClosedPlain", closed, parent, "ok"),
    ("ClosedGeneric", closed, parent, "ok"),
    ("Nearest", derived, target.GetType("Sample.Middle", true), "ok"),
    ("Reordered", reordered, projected, "ok"),
    ("FixedBase", target.GetType("Sample.Fixed", true)!, projected, "ok"),
    ("HiddenStart", target.GetType("Sample.Hidden", true)!, parent, "access"),
    ("HiddenMember", target.GetType("Sample.Restricted", true)!, parent, "access"),
    ("ForeignBase", target.GetType("Sample.Foreign", true)!, realBase, "ok"),
    ("NeighborControl", decoy, decoy, "ok"),
    ("InheritedRead", child, outside.GetType("Sample.StaticBase", true), "ok"),
    ("Missing", derived, null, "missing"),
    ("Control", derived, derived, "ok")
};

static void Observe(List<string> rows, MethodInfo method, string expected)
{
    var execute = method.CreateDelegate<Func<int, int>>();
    foreach (int x in new[] { 17, -3, 0, int.MinValue, int.MaxValue })
    {
        string outcome;
        int value = 0;
        try { value = execute(x); outcome = "ok"; }
        catch (MissingMethodException) { outcome = "missing"; }
        catch (MethodAccessException) { outcome = "access"; }
        if (outcome != expected) throw new InvalidDataException($"Unexpected {method.Name} outcome {outcome}.");
        rows.Add($"{x} {outcome} {value}");
    }
}

using var pe = new PEReader(File.OpenRead(Source("Caller", "Caller")));
var metadata = pe.GetMetadataReader();
var direct = new List<string>();
var foreign = new List<string>();
foreach (var (wrapper, start, owner, expected) in cases)
{
    var method = entry.GetMethod(wrapper)!;
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (il is not [0x02, 0x28, _, _, _, _, 0x2a])
        throw new InvalidDataException($"Expected ldarg.0, call, ret in {wrapper}.");
    var token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(2));
    EntityHandle handle = MetadataTokens.EntityHandle(token);
    bool generic = wrapper is "Generic" or "ClosedGeneric";
    if (generic != (handle.Kind == HandleKind.MethodSpecification))
        throw new InvalidDataException($"Unexpected call kind in {wrapper}.");
    if (generic)
        handle = metadata.GetMethodSpecification((MethodSpecificationHandle)handle).Method;
    var member = metadata.GetMemberReference((MemberReferenceHandle)handle);
    if (caller.ManifestModule.ResolveType(MetadataTokens.GetToken(member.Parent)) != start)
        throw new InvalidDataException($"Unexpected MemberRef parent in {wrapper}.");

    MethodBase? bound = null;
    try { bound = caller.ManifestModule.ResolveMethod(token); }
    catch (MissingMethodException) when (owner == null) { }
    if (bound?.DeclaringType != owner || (generic && bound!.GetGenericArguments().Single() != typeof(int)))
        throw new InvalidDataException($"Unexpected declaring method in {wrapper}.");
    string id = owner == null ? "-" : Convert.ToHexString(owner.Module.ModuleVersionId.ToByteArray());
    int rid = (owner?.MetadataToken ?? 0) & 0xffffff;
    int declaration = bound?.MetadataToken ?? 0;
    var rows = wrapper is "ForeignBase" or "NeighborControl" or "InheritedRead" ? foreign : direct;
    rows.Add($"{wrapper} {method.MetadataToken} {MetadataTokens.GetToken(handle)} {id} {rid} {declaration}");
    Observe(rows, method, expected);
    Console.WriteLine($"{wrapper}: {start} -> {owner} 0x{declaration:X8}, {expected}");
}

// Calling the inherited method must initialize the declaring base only.
try
{
    System.Runtime.CompilerServices.RuntimeHelpers.RunClassConstructor(child.TypeHandle);
    throw new InvalidDataException("Expected the derived initializer to overflow.");
}
catch (TypeInitializationException error) when (error.InnerException is OverflowException)
{
    if (entry.GetMethod("InheritedRead")!.CreateDelegate<Func<int, int>>()(17) != 13)
        throw new InvalidDataException("The base value was not preserved.");
    Console.WriteLine("StaticChild: explicit initialization failed, inherited StaticBase.Read still returned 13");
}

// The MethodSpecs below are local. Their bodies must bind two inherited
// methods, one with an erased owner argument and one with a fixed argument.
var through = entry.GetMethod("Through")!;
var inner = entry.GetMethod("Inner", BindingFlags.Static | BindingFlags.NonPublic)!;
static int[] Calls(MethodInfo method)
{
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    if (il is not [2, 0x28, _, _, _, _, 2, 0x28, _, _, _, _, 0x58, 0x2a])
        throw new InvalidDataException($"Unexpected composite call in {method.Name}.");
    return [BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(2)), BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(8))];
}
var calls = Calls(through);
var nested = Calls(inner);
foreach (var (index, argument) in new[] { (0, typeof(int)), (1, typeof(uint)) })
{
    var local = caller.ManifestModule.ResolveMethod(calls[index])!;
    var first = caller.ManifestModule.ResolveMethod(nested[0], null, [argument])!;
    var second = caller.ManifestModule.ResolveMethod(nested[1], null, [argument])!;
    if (local.DeclaringType != entry || local.MetadataToken != inner.MetadataToken ||
        local.GetGenericArguments().Single() != argument ||
        first.DeclaringType != parent || second.DeclaringType != projected)
        throw new InvalidDataException("Unexpected generic caller projection.");
}
string callerId = Convert.ToHexString(caller.ManifestModule.ModuleVersionId.ToByteArray());
direct.Add($"Through {through.MetadataToken} 0 {callerId} {entry.MetadataToken & 0xffffff} {inner.MetadataToken}");
Observe(direct, through, "ok");
Console.WriteLine("Through: Inner<int>, Inner<uint> -> Base.Step, ProjectBase<int>.Project");

// A matching type/method in the unrelated Neighbor image must not replace
// the absent AssemblyRef, nor the wrong overload in the requested image.
foreach (bool wrong in new[] { false, true })
{
    var isolated = new AssemblyLoadContext("Foreign", isCollectible: true);
    Load("Neighbor", "Neighbor", isolated);
    if (wrong && Load("Wrong", "Outside", isolated).FullName != outside.FullName)
        throw new InvalidDataException("Expected the same Outside identity.");
    Load("Target", "InheritedTarget", isolated);
    var other = Load("Caller", "Caller", isolated).GetType("Entry", true)!;
    var foreignCall = other.GetMethod("ForeignBase")!;
    if (wrong)
    {
        var misses = new List<string>();
        Observe(misses, foreignCall, "missing");
        Console.WriteLine($"ForeignBase: {misses.Count} MissingMethodException results with wrong overload");
    }
    else
    {
        var run = foreignCall.CreateDelegate<Func<int, int>>();
        try
        {
            run(17);
            throw new InvalidDataException("Unexpected resolution to the unrelated neighbor.");
        }
        catch (FileNotFoundException) { }
        Load("Outside", "Outside", isolated);
        if (run(17) != step.CreateDelegate<Func<int, int>>()(17))
            throw new InvalidDataException("Incorrect result after loading Outside.");
        Console.WriteLine("ForeignBase: FileNotFoundException, same delegate recovered");
    }
    isolated.Unload();
}
File.WriteAllLines(Path.Combine(args[0], "expected.txt"), direct);
File.WriteAllLines(Path.Combine(args[0], "foreign.txt"), foreign);
Console.WriteLine($"Microsoft .NET {Environment.Version}: {cases.Length} MemberRefs, one local generic caller, " +
                  $"{direct.Count + foreign.Count - cases.Length - 1} observed calls");
context.Unload();
