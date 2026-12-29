using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException("Unexpected runtime");

var cases = typeof(EventCases);
var publisher = cases.GetNestedType("Publisher", BindingFlags.NonPublic)!;
var alternate = cases.GetNestedType("Alternate", BindingFlags.NonPublic)!;
byte[] Body(string name) => cases.GetMethod(name)!.GetMethodBody()!.GetILAsByteArray()!;
using (var metadata = new StreamWriter("fields.tsv"))
{
    metadata.WriteLine(Convert.ToHexString(Body(nameof(EventCases.ExchangeSlot))));
    metadata.WriteLine(Convert.ToHexString(Body(nameof(EventCases.SelectedSlot))));
    foreach (string name in new[] { "Field", "Backup", "Readonly", "Other", "Shared" })
        metadata.WriteLine($"{name}\t{publisher.GetField(name)!.MetadataToken:X8}");
    metadata.WriteLine($"Alternate\t{alternate.GetField("Field")!.MetadataToken:X8}");
}

var inputs = new[] { 0, 1, -1, int.MinValue, int.MaxValue };
foreach (var method in cases.GetMethods(BindingFlags.Static | BindingFlags.Public))
{
    var action = method.CreateDelegate<Func<int, int>>();
    Console.WriteLine($"EventCases\t{method.Name}\t" + string.Join("\t", inputs.Select(action)));
}
