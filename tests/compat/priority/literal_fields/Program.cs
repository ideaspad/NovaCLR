using System.Globalization;
using System.Reflection.Metadata;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (args.Length != 1 || Environment.Version.ToString() != "10.0.14" || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException();
var rows = Literal.Read(args[0]);
if (rows.Length != 5577) throw new InvalidDataException("Unexpected inventory size");
File.WriteAllLines("inventory.tsv", rows.Select(item => item.Row));
foreach (var item in rows) item.CheckRuntime();
foreach (var (label, opcode) in new[] { ("Load", ILOpCode.Ldsfld), ("Addr", ILOpCode.Ldsflda),
                                        ("Handle", ILOpCode.Ldtoken) })
{
    int index = 0;
    foreach (var group in rows.Chunk(96)) Emitter.Emit($"{label}{index++:D3}", group, opcode);
}
