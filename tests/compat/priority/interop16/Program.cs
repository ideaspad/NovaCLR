using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
Console.WriteLine(Environment.Version);
Console.WriteLine($"{typeof(ThinReceiver).GetMethod(nameof(ThinReceiver.Collect))!.MetadataToken:X8}");
foreach (var type in new[] {typeof(InteropCases), typeof(InteropBoundaries)})
{
    var methods = type.GetMethods(BindingFlags.Static | BindingFlags.Public);
    foreach (var method in methods.OrderBy(m => m.Name, StringComparer.Ordinal))
    {
        var invoke = method.CreateDelegate<Func<int, int>>();
        Console.WriteLine($"{method.MetadataToken:X8}\t{type.Name}\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
    }
}
