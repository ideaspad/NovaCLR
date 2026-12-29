using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var values = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var type in new[] { typeof(HandleRounds), typeof(MixedRounds), typeof(MixedRounds), typeof(MixedRounds) })
{
    foreach (var method in type.GetMethods(BindingFlags.Public | BindingFlags.Static))
    {
        var call = method.CreateDelegate<Func<int, int>>();
        int Invoke(int x)
        {
            try { return call(x); }
            catch (InvalidOperationException) when (type == typeof(MixedRounds) && x == 0 &&
                                                    method.Name is "Interrupt" or "Release") { return 0; }
            catch (ArgumentException) when (x == 0 && method.Name == "Detach") { return 0; }
        }
        Console.WriteLine($"{type.Name}\t{method.Name}\t" + string.Join("\t", values.Select(Invoke)));
    }
}

var methods = new[] { nameof(HandleRounds.Exact), nameof(HandleRounds.Unsigned) };
File.WriteAllLines("bodies.txt", methods.Select(name =>
    Convert.ToHexString(typeof(HandleRounds).GetMethod(name).GetMethodBody().GetILAsByteArray())));
