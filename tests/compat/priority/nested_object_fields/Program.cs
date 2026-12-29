using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
var type = typeof(NestedFields);
foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"NestedFields\t{method.Name}\t" + string.Join("\t", inputs.Select(call)));
}

// Take all tokens from the actual Release build. The negative test changes
// one call operand in a separate file and never runs that image on .NET.
MethodInfo Helper(string name) => type.GetMethod(name, BindingFlags.Static | BindingFlags.NonPublic);
var check = Helper("Check").GetMethodBody().GetILAsByteArray();
var collect = BitConverter.ToInt32(check, 1);
if (check[0] != 0x28 || type.Module.ResolveMethod(collect) != typeof(GC).GetMethod("Collect", Type.EmptyTypes))
    throw new InvalidDataException();
var items = typeof(Leaf).GetField("Items", BindingFlags.Instance | BindingFlags.NonPublic);
var slots = type.GetMethod(nameof(NestedFields.TwoSlots));
File.WriteAllLines("sites.txt", new[]
{
    $"{items.MetadataToken:X8}", $"{collect:X8}", $"{slots.MetadataToken:X8}",
    $"{Helper("Write").MetadataToken:X8}", $"{Helper("WriteNumbers").MetadataToken:X8}",
    $"{Helper("WriteObject").MetadataToken:X8}", Convert.ToHexString(slots.GetMethodBody().GetILAsByteArray())
});
