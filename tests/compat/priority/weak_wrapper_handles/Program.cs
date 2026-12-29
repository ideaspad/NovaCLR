using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(WeakOwners).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakOwners\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}

foreach (var method in typeof(WrongOwners).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var call = method.CreateDelegate<Func<int, int>>();
    foreach (int input in values)
    {
        try { call(input); }
        catch (InvalidCastException) { continue; }
        throw new InvalidOperationException($"Unexpected cast in {method.Name}");
    }
}
