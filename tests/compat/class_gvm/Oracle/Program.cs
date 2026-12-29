using System.Buffers.Binary;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Globalization;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10) throw new InvalidOperationException("Expected .NET 10");
Console.WriteLine(Environment.Version);
using var writer = new StreamWriter("rows.txt");
var types = typeof(Root).Assembly.GetTypes().Where(typeof(Root).IsAssignableFrom).ToArray();
const BindingFlags declared = BindingFlags.DeclaredOnly | BindingFlags.Instance | BindingFlags.Public;
int maps = 0, pairs = 0, calls = 0;
foreach (var owner in types)
{
    foreach (var slot in owner.GetMethods(declared).Where(m => m.IsVirtual && m.IsGenericMethodDefinition))
    {
        var entries = new List<string>();
        foreach (var type in types.Where(t => !t.IsAbstract && owner.IsAssignableFrom(t)))
        {
            Type? current = type;
            MethodInfo? target = null;
            while (current != null && target == null)
            {
                target = current.GetMethods(declared).SingleOrDefault(m =>
                    m.IsVirtual && m.GetBaseDefinition() == slot.GetBaseDefinition());
                current = current.BaseType;
            }
            if (target == null || target.IsAbstract) throw new InvalidDataException("Missing target");
            entries.Add($"{type.MetadataToken} {target.MetadataToken}");
            ++pairs;
        }
        writer.WriteLine($"M {slot.MetadataToken} {entries.Count} {string.Join(' ', entries)}");
        ++maps;
    }
}
foreach (var method in typeof(VirtualCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var run = method.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -19, 0, 37, int.MaxValue })
    {
        writer.WriteLine($"I {method.Name} {input} {run(input)}");
        ++calls;
    }
}
if (maps != 10 || pairs != 35 || calls != 55) throw new InvalidDataException("Fixture changed");
var signed = typeof(Root).GetMethods(declared).Single(m =>
    m.Name == nameof(Root.Read) && m.GetParameters()[1].ParameterType == typeof(int));
var original = typeof(VirtualCases).GetMethod("Original", BindingFlags.Static | BindingFlags.NonPublic)!;
var il = original.GetMethodBody()!.GetILAsByteArray()!;
int spec = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(4));
if (il.Length != 9 || il[3] != 0x6f || spec >> 24 != 43 ||
    !signed.MakeGenericMethod(typeof(int)).Equals(original.Module.ResolveMethod(spec)))
    throw new InvalidDataException("Expected callvirt to a closed MethodSpec");
try
{
    signed.MakeGenericMethod(typeof(string));
    throw new InvalidDataException("struct constraint was ignored");
}
catch (ArgumentException)
{
    writer.WriteLine($"X {spec} {signed.MetadataToken} {VirtualCases.TextOnly(37)}");
}
foreach (var face in new[] { typeof(IView), typeof(IAnother), typeof(IDefault) })
{
    var receivers = face.Assembly.GetTypes().Where(t => !t.IsAbstract && face.IsAssignableFrom(t)).ToArray();
    foreach (var slot in face.GetMethods(declared))
    {
        var entries = new List<string>();
        foreach (var receiver in receivers)
        {
            var mappings = receiver.GetInterfaceMap(face);
            int index = Array.IndexOf(mappings.InterfaceMethods, slot);
            var body = mappings.TargetMethods[index];
            if (!body.IsGenericMethodDefinition || body.IsAbstract)
                throw new InvalidDataException("Missing generic interface target");
            entries.Add($"{receiver.MetadataToken} {body.MetadataToken}");
            ++pairs;
        }
        writer.WriteLine($"F {slot.MetadataToken} {entries.Count} {string.Join(' ', entries)}");
        ++maps;
    }
}
foreach (var method in typeof(InterfaceCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var run = method.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -19, 0, 37, int.MaxValue })
    {
        writer.WriteLine($"J {method.Name} {input} {run(input)}");
        ++calls;
    }
}
if (maps != 15 || pairs != 58 || calls != 110) throw new InvalidDataException("Interface fixture changed");
foreach (Type branch in new[] { typeof(IAlternative), typeof(IReabstract) })
{
    byte[] bytes = ReplaceMarker(branch);
    File.WriteAllBytes(branch.Name + ".dll", bytes);
    Type cases = Assembly.Load(bytes).GetType(nameof(InterfaceCases), true)!;
    Func<int, int> Bind(string name) => cases.GetMethod(name)!.CreateDelegate<Func<int, int>>();
    const int input = 37;
    var expected = branch == typeof(IAlternative)
        ? typeof(System.Runtime.AmbiguousImplementationException)
        : typeof(EntryPointNotFoundException);
    try
    {
        Bind(nameof(InterfaceCases.SpecificBody))(input);
        throw new InvalidDataException("Expected interface dispatch error");
    }
    catch (Exception ex) when (ex.GetType() == expected)
    {
        int caught = Bind(nameof(InterfaceCases.Caught))(input);
        int normal = Bind(nameof(InterfaceCases.DefaultBody))(input);
        int slot = typeof(IDefault).GetMethod(nameof(IDefault.Value))!.MetadataToken;
        writer.WriteLine($"Y {slot} {typeof(SpecificReader).MetadataToken} {input} {expected.FullName} {caught} {normal}");
    }
}
Console.WriteLine($"maps={maps} pairs={pairs} calls={calls} faults=2");

// Change only the marker edge, keeping the same MethodSpec and IL at
// both a failing call site and a second receiver that still works.
static byte[] ReplaceMarker(Type branch)
{
    byte[] bytes = File.ReadAllBytes(typeof(IDefault).Assembly.Location);
    using var pe = new PEReader(new MemoryStream(bytes));
    var reader = pe.GetMetadataReader();
    int width = reader.GetTableRowSize(TableIndex.InterfaceImpl);
    if (width != 4) throw new InvalidDataException("Expected small InterfaceImpl indices");
    var chosen = reader.GetTypeDefinition((TypeDefinitionHandle)MetadataTokens.Handle(typeof(SpecificReader).MetadataToken));
    var row = chosen.GetInterfaceImplementations().Single(h =>
        MetadataTokens.GetToken(reader.GetInterfaceImplementation(h).Interface) == typeof(IMarker).MetadataToken);
    int offset = pe.PEHeaders.MetadataStartOffset + reader.GetTableMetadataOffset(TableIndex.InterfaceImpl)
               + (MetadataTokens.GetRowNumber(row) - 1) * width + 2;
    BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset), checked((ushort)((branch.MetadataToken & 0xffffff) << 2)));
    return bytes;
}
