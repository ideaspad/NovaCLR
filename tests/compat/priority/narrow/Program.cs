using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var assembly = new PersistedAssemblyBuilder(new AssemblyName("NarrowSlots"), typeof(object).Assembly);
var module = assembly.DefineDynamicModule("NarrowSlots");
var type = module.DefineType("Storage", TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed);
Type[] widths = [typeof(bool), typeof(char), typeof(short), typeof(ushort), typeof(uint)];
foreach (var width in widths)
{
    var method = type.DefineMethod(width.Name, MethodAttributes.Public | MethodAttributes.Static,
        typeof(int), [typeof(int)]);
    var il = method.GetILGenerator();
    il.DeclareLocal(width);
    // Deliberately omit conv.* so that only stloc/ldloc enforce the storage width.
    il.Emit(OpCodes.Ldarg_0);
    il.Emit(OpCodes.Ldc_I4, 0x1234abc5);
    il.Emit(OpCodes.Add);
    il.Emit(OpCodes.Stloc_0);
    il.Emit(OpCodes.Ldloc_0);
    il.Emit(OpCodes.Ret);
}
type.CreateType();
assembly.Save("NarrowSlots.dll");
var compiled = Assembly.Load(File.ReadAllBytes("NarrowSlots.dll")).GetType("Storage", true)!;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var stream = new StreamWriter("slots.tsv");
foreach (var width in widths)
{
    var invoke = compiled.GetMethod(width.Name)!.CreateDelegate<Func<int, int>>();
    stream.WriteLine($"Storage\t{width.Name}\t{string.Join("\t", inputs.Select(invoke))}");
}
Console.WriteLine(Environment.Version);
