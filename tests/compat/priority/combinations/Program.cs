using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var stream = new StreamWriter("mixed.tsv");
var methods = typeof(MixedCases).GetMethods(BindingFlags.Static | BindingFlags.Public);
foreach (var method in methods.OrderBy(m => m.Name, StringComparer.Ordinal))
{
    var invoke = method.CreateDelegate<Func<int, int>>();
    stream.WriteLine($"MixedCases\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
}
Console.WriteLine(Environment.Version);
