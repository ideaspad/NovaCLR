using System.Globalization;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10)
    throw new InvalidOperationException("Expected Microsoft .NET 10");
Console.WriteLine(Environment.Version);

const BindingFlags declared = BindingFlags.DeclaredOnly | BindingFlags.Public |
                              BindingFlags.NonPublic | BindingFlags.Instance;
using var writer = new StreamWriter("rows.txt");
Type[] receivers = [typeof(Root), typeof(Middle), typeof(Inherited), typeof(Final),
                    typeof(Beyond), typeof(Hidden), typeof(Leaf), typeof(NonVirtual)];
int maps = 0, calls = 0, rejects = 0;
foreach (Type owner in receivers)
{
    foreach (MethodInfo slot in owner.GetMethods(declared))
    {
        var rows = new List<string>();
        if (slot.IsVirtual)
        {
            foreach (Type receiver in receivers.Where(owner.IsAssignableFrom))
            {
                Type? cursor = receiver;
                MethodInfo? target = null;
                while (cursor != null && target == null)
                {
                    target = cursor.GetMethods(declared).SingleOrDefault(m =>
                        m.IsVirtual && m.GetBaseDefinition() == slot.GetBaseDefinition());
                    cursor = cursor.BaseType;
                }
                if (target == null)
                    throw new InvalidOperationException("Missing override target");
                rows.Add($"{receiver.MetadataToken} {target.MetadataToken}");
            }
        }
        writer.WriteLine($"M {slot.MetadataToken} {rows.Count} {string.Join(' ', rows)}");
        ++maps;
    }
}
// The public class slot and the explicit interface slot have distinct targets.
var implementation = typeof(Explicit).GetInterfaceMap(typeof(IFace));
var publicSlot = typeof(Explicit).GetMethod("Score")!;
writer.WriteLine($"M {implementation.InterfaceMethods.Single().MetadataToken} 1 " +
                 $"{typeof(Explicit).MetadataToken} {implementation.TargetMethods.Single().MetadataToken}");
writer.WriteLine($"M {publicSlot.MetadataToken} 1 {typeof(Explicit).MetadataToken} {publicSlot.MetadataToken}");
writer.WriteLine($"M {typeof(AbstractRoot).GetMethod("Score")!.MetadataToken} 0");
writer.WriteLine($"M {typeof(IDefault).GetMethod("Score")!.MetadataToken} 0");
maps += 4;
foreach (Type type in new[] {typeof(AbstractGeneric<>), typeof(Generic<>),
                              typeof(GenericMethod), typeof(Protected), typeof(IGeneric<>)})
{
    var method = type.GetMethods(declared).Single(m => m.Name == "Score");
    writer.WriteLine($"R {method.MetadataToken}");
    ++rejects;
}
// Flip a flag on the original slot or the override in a private NovaCLR-only copy.
writer.WriteLine($"X {typeof(Root).GetMethod("Score", [typeof(int)])!.MetadataToken} " +
                 $"{typeof(Middle).GetMethod("Score", [typeof(int)])!.MetadataToken}");
foreach (var entry in typeof(DispatchCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var run = entry.CreateDelegate<Func<int, int>>();
    foreach (int input in new[] { int.MinValue, -19, -1, 0, 3, 127, int.MaxValue })
    {
        writer.WriteLine($"I {entry.Name} {input} {run(input)}");
        ++calls;
    }
}
if (maps != 14 || calls != 84 || rejects != 5)
    throw new InvalidOperationException($"Unexpected coverage {maps} {calls} {rejects}");
Console.WriteLine($"maps={maps} calls={calls} unsupported={rejects} invalid=2");
