using System;
using System.Globalization;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(WeakContainers).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    if (method.Name == nameof(WeakContainers.Unchanged)) continue;
    var call = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakContainers\t{method.Name}\t" + string.Join("\t", values.Select(call)));
}

foreach (var method in typeof(WrongContainers).GetMethods(BindingFlags.Public | BindingFlags.Static))
{
    var call = method.CreateDelegate<Func<int, int>>();
    foreach (int input in values)
    {
        try { call(input); }
        catch (ArrayTypeMismatchException) when (method.Name is nameof(WrongContainers.Different)
            or nameof(WrongContainers.Untyped) or nameof(WrongContainers.Foreign)) { continue; }
        catch (IndexOutOfRangeException) when (method.Name is nameof(WrongContainers.Bounds)
            or nameof(WrongContainers.Negative)) { continue; }
        catch (InvalidCastException) when (method.Name == nameof(WrongContainers.WrongCast)) { continue; }
        throw new InvalidOperationException($"Unexpected store to {method.Name}");
    }
    foreach (int input in values)
        if (WeakContainers.Unchanged(input) != (input ^ 79))
            throw new InvalidOperationException($"Failed store changed {method.Name}");
}
