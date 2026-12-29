using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in typeof(WeakCycles).GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakCycles\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}

var body = typeof(WeakCycles).GetMethod(nameof(WeakCycles.OutputSlot)).GetMethodBody();
var bytes = body.GetILAsByteArray();
var saved = new[] { Convert.ToHexString(bytes) }.Concat(
    body.LocalVariables.Select(v => $"{v.LocalIndex} {v.LocalType}"));
File.WriteAllLines("slots.txt", saved);
File.WriteAllText("constraint.txt", typeof(Bound<>).MetadataToken.ToString(CultureInfo.InvariantCulture));
