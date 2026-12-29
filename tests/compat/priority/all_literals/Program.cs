using System.Globalization;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 1 || Environment.Version.ToString() != "10.0.14" || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException();
var rows = Literal.Read(args[0]);
Console.WriteLine($"{Environment.Version} {rows.Length}");
File.WriteAllLines("inventory.tsv", rows.Select(item => item.Row));
foreach (var group in rows.GroupBy(item => (item.Primitive, item.Enum)))
    Console.WriteLine($"{group.Key} {group.Count()}");
foreach (var item in rows) item.CheckRuntime();
int index = 0;
foreach (var group in rows.Chunk(96)) Emitter.Emit($"Fields{index++:D3}", group);
