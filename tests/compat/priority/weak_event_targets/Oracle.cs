using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException("Unexpected runtime");

var cases = typeof(WeakEventCases);
var body = cases.GetMethod(nameof(WeakEventCases.OutputSlot))!.GetMethodBody()!;
int Slot(Type type) => body.LocalVariables.Single(v => v.LocalType == type).LocalIndex;
File.WriteAllLines("slots.txt", new[]
{
    Convert.ToHexString(body.GetILAsByteArray()!),
    Slot(typeof(Action<int>)).ToString(),
    Slot(cases.GetNestedType("Notice", BindingFlags.NonPublic)!).ToString(),
    Slot(typeof(object)).ToString()
});

var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in cases.GetMethods(BindingFlags.Static | BindingFlags.Public).OrderBy(m => m.MetadataToken))
{
    var run = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"WeakEventCases\t{method.Name}\t" + string.Join("\t", inputs.Select(run)));
}
