using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.ToString() != "10.0.14" || args.Length != 2) return 1;
var target = Assembly.LoadFile(Path.GetFullPath(args[0])).GetType("InlineCases", true)!;
var opcodes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(c => unchecked((ushort)c.Value));
var names = new HashSet<string>(StringComparer.Ordinal);
int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
using var cases = new StreamWriter("cases.tsv");
foreach (var line in File.ReadLines(args[1]))
{
    var parts = line.Split('\t');
    var (name, library, owner, field) = (parts[0], parts[1], parts[2], parts[3]);
    var info = Assembly.Load(library).GetType(owner, true)!
        .GetField(field, BindingFlags.DeclaredOnly | BindingFlags.Public | BindingFlags.Static)!;
    if (!info.IsLiteral || !names.Add(name)) throw new InvalidDataException(line);
    var actual = info.GetRawConstantValue()!;
    var method = target.GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
    CheckBody(method, opcodes);
    var fn = method.CreateDelegate<Func<int, int>>();
    cases.Write("InlineCases\t" + name);
    foreach (var input in inputs)
    {
        int expected;
        if (actual is null) expected = ~input;
        else if (actual is string text)
        {
            expected = input;
            foreach (var c in text) expected = unchecked(31 * expected + c);
        }
        else if (actual is float f) expected = BitConverter.SingleToInt32Bits(f) ^ input;
        else
        {
            ulong bits = actual switch
            {
                double d => BitConverter.DoubleToUInt64Bits(d),
                ulong u => u,
                _ => unchecked((ulong)Convert.ToInt64(actual, CultureInfo.InvariantCulture))
            };
            expected = unchecked((int)(input == 0 ? bits : bits >> 32)) ^ input;
        }
        if (fn(input) != expected)
            throw new InvalidDataException($"{line} {input} {fn(input)} vs {expected}");
        cases.Write("\t" + expected);
    }
    cases.WriteLine();
}
if (names.Count != target.GetMethods(BindingFlags.Public | BindingFlags.Static).Length) return 2;
Console.WriteLine($"{Environment.Version} {names.Count}");
return 0;

// Decode operand widths instead of searching the raw bytes for opcode patterns.
// This is restricted to the compiler-generated straight-line and loop bodies here.
static void CheckBody(MethodInfo method, IReadOnlyDictionary<ushort, OpCode> codes)
{
    var il = method.GetMethodBody()!.GetILAsByteArray()!;
    for (int offset = 0; offset < il.Length;)
    {
        ushort value = il[offset++];
        if (value == 0xfe) value = (ushort)(0xfe00 | il[offset++]);
        var code = codes[value];
        var size = code.OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineI or OperandType.ShortInlineVar or OperandType.ShortInlineBrTarget => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineBrTarget or OperandType.InlineI or OperandType.InlineMethod
                or OperandType.InlineString or OperandType.ShortInlineR => 4,
            OperandType.InlineI8 or OperandType.InlineR => 8,
            _ => throw new InvalidDataException($"{method.Name} unexpected opcode {code}")
        };
        if (offset + size > il.Length) throw new InvalidDataException(method.Name);
        if (code.OperandType == OperandType.InlineMethod)
        {
            var target = method.Module.ResolveMethod(BitConverter.ToInt32(il, offset))!;
            if (!(target.DeclaringType == typeof(string) && target.Name is "get_Chars" or "get_Length") &&
                !(target.DeclaringType == typeof(BitConverter) &&
                  target.Name is "SingleToInt32Bits" or "DoubleToUInt64Bits"))
                throw new InvalidDataException($"{method.Name} unexpected call {target.Name}");
        }
        offset += size;
    }
}
