using System.Reflection;
using System.Text.Unicode;
if (Environment.Version.ToString() != "10.0.14") throw new InvalidOperationException();
// Regenerate with the 10.0.14 runtime from the repository root.
if (args.Length != 1) throw new ArgumentException("Expected the destination .inc path.");
using var output = new StreamWriter(args[0]);
output.WriteLine("// Generated from .NET 10.0.14 public properties by tests/compat/priority/unicode_ranges.");
foreach (var p in typeof(UnicodeRanges).GetProperties(BindingFlags.Static|BindingFlags.Public).OrderBy(p => p.Name,StringComparer.Ordinal)) {
    var range = (UnicodeRange)p.GetValue(null)!;
    if (!ReferenceEquals(range,p.GetValue(null))) throw new InvalidOperationException(p.Name);
    output.WriteLine($"    {{\"get_{p.Name}\", 0x{range.FirstCodePoint:X}, {range.Length}}},");
}
