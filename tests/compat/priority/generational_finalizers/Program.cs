using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(GenerationCases).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"GenerationCases\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
