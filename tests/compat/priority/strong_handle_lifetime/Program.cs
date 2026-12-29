using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(StrongHandles).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"StrongHandles\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}
