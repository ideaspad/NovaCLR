using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10) throw new InvalidOperationException("Expected .NET 10");
Console.WriteLine(Environment.Version);
using var writer = new StreamWriter("rows.txt");
var assembly = typeof(Factory).Assembly;
var types = assembly.GetTypes().Where(t =>
    typeof(Factory).IsAssignableFrom(t) || typeof(Wide).IsAssignableFrom(t)).ToArray();
const BindingFlags declared = BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.Instance;
var slots = types.SelectMany(t => t.GetMethods(declared)).Where(m =>
    m.IsVirtual && (m.Name != "Create" || m.GetParameters().Single().ParameterType == typeof(int))).ToArray();
int maps = 0, pairs = 0, calls = 0;
var face = typeof(IFactory);
var declaration = face.GetMethod(nameof(IFactory.Make))!;
var interfaceRows = new List<string>();
foreach (var type in types.Where(t => !t.IsAbstract && face.IsAssignableFrom(t)))
{
    var receiver = Activator.CreateInstance(type)!;
    var target = type.GetInterfaceMap(face).TargetMethods.Single();
    var value = (Item)declaration.Invoke(receiver, [17])!;
    if (Direct(target, receiver).Value != value.Value)
        throw new InvalidDataException("Interface map disagrees with runtime dispatch");
    interfaceRows.Add($"{type.MetadataToken} {target.MetadataToken}");
    ++pairs;
}
writer.WriteLine($"M {declaration.MetadataToken} {interfaceRows.Count} {string.Join(' ', interfaceRows)}");
++maps;

foreach (var method in slots)
{
    var rows = new List<string>();
    Type kind = method.GetParameters().Single().ParameterType;
    object arg = kind == typeof(int) ? (object)17 : 17u;
    foreach (var type in types.Where(t => !t.IsAbstract && method.DeclaringType!.IsAssignableFrom(t)))
    {
        var receiver = Activator.CreateInstance(type)!;
        var actual = (Item)method.Invoke(receiver, [arg])!;
        var body = slots.Single(m => !m.IsAbstract && m.DeclaringType!.IsAssignableFrom(type) &&
            m.GetParameters().Single().ParameterType == kind && Direct(m, receiver).Value == actual.Value);
        rows.Add($"{type.MetadataToken} {body.MetadataToken}");
        ++pairs;
    }
    writer.WriteLine($"M {method.MetadataToken} {rows.Count} {string.Join(' ', rows)}");
    ++maps;
}
foreach (var entry in typeof(FactoryCases).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var invoke = entry.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -21, 0, 37, int.MaxValue })
    {
        writer.WriteLine($"I {entry.Name} {input} {invoke(input)}");
        ++calls;
    }
}
if (maps != 23 || pairs != 125 || calls != 95)
    throw new InvalidDataException("Unexpected coverage");
Console.WriteLine($"maps={maps} pairs={pairs} calls={calls}");

// An ordinary call bypasses virtual dispatch. Each body has a distinct
// output at 17, so Single resolves the actual virtual target independently.
static Item Direct(MethodInfo method, object receiver)
{
    var direct = new DynamicMethod("Direct", typeof(object), [typeof(object)]);
    var il = direct.GetILGenerator();
    il.Emit(OpCodes.Ldarg_0);
    il.Emit(OpCodes.Castclass, method.DeclaringType!);
    il.Emit(OpCodes.Ldc_I4, 17);
    il.Emit(OpCodes.Call, method);
    il.Emit(OpCodes.Ret);
    return (Item)direct.CreateDelegate<Func<object, object>>()(receiver);
}
