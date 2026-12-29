using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var stream = new StreamWriter("early.tsv");
var suite = Assembly.Load(File.ReadAllBytes("Earlier.dll")).GetType("Earlier", true);
foreach (var method in suite.GetMethods(BindingFlags.Public | BindingFlags.Static).OrderBy(m => m.Name))
{
    var invoke = method.CreateDelegate<Func<int, int>>();
    stream.WriteLine($"Earlier\t{method.Name}\t{string.Join("\t", inputs.Select(invoke))}");
}
Console.WriteLine(Environment.Version);
