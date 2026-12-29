using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Security.Cryptography;

if (Environment.Version.Major != 10) throw new InvalidOperationException("Requires .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
int[] inputs = [
    int.MinValue, int.MinValue + 1, -16777217, -65536, -46341, -1, 0, 1, 2, 3,
    31, 32, 63, 64, 46341, 65536, 16777217, int.MaxValue - 1, int.MaxValue
];
var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => unchecked((ushort)op.Value));
var operations = new HashSet<ushort>();

// Walk complete instructions. The JIT's exception stack does not reliably
// expose original IL offsets, so each faulting fixture has a single trap site.
int TrapSite(MethodInfo method)
{
    var il = method.GetMethodBody().GetILAsByteArray();
    int site = -1;
    int division = -1;
    for (int pc = 0; pc < il.Length;)
    {
        int offset = pc;
        ushort code = il[pc++];
        if (code == 0xfe) code = (ushort)(0xfe00 | il[pc++]);
        operations.Add(code);
        var op = codes[code];
        pc += op.OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineI or OperandType.InlineBrTarget or OperandType.ShortInlineR or
                OperandType.InlineMethod or OperandType.InlineField => 4,
            OperandType.InlineR or OperandType.InlineI8 => 8,
            _ => throw new InvalidDataException(op.Name)
        };
        if (pc > il.Length) throw new InvalidDataException(method.Name);
        if (code is >= 0x5b and <= 0x5e)
        {
            // Floating division cannot throw. Multiple such operations are
            // fine unless the reference reports an exception at an unknown site.
            division = division == -1 ? offset : -2;
        }
        if (code is >= 0xd6 and <= 0xdb or >= 0x82 and <= 0x89 or >= 0xb3 and <= 0xba)
        {
            if (site != -1)
                throw new InvalidDataException($"ambiguous trap in {method.Name}");
            site = offset;
        }
    }
    return site < 0 ? division : site;
}

using var rows = new StreamWriter(args[0]);
int count = 0, failures = 0;
var methods = typeof(NumberCases).GetMethods(BindingFlags.Public | BindingFlags.Static);
foreach (var method in methods)
{
    var execute = method.CreateDelegate<Func<int, int, int>>();
    int trap = TrapSite(method);
    foreach (int x in inputs)
    foreach (int y in inputs)
    {
        int result = 0, offset = -1;
        string reason = "-";
        try { result = execute(x, y); }
        catch (ArithmeticException e)
        {
            if (trap < 0) throw;
            offset = trap;
            reason = e.GetType().FullName;
            ++failures;
        }
        rows.WriteLine($"{method.Name} {x} {y} {result} {offset} {reason}");
        ++count;
    }
}
foreach (ushort required in new ushort[] {
    0x21, 0x22, 0x23, 0x28, 0x5b, 0x5c, 0x5d, 0x5e, 0x62, 0x63, 0x64,
    0x6a, 0x6b, 0x6c, 0x6e, 0x76, 0x85, 0xb7, 0xb9, 0xba, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb
})
{
    if (!operations.Contains(required)) throw new InvalidDataException($"missing opcode {required:x}");
}
var dll = File.ReadAllBytes(typeof(NumberCases).Assembly.Location);
Console.WriteLine($".NET {Environment.Version} methods={methods.Length} rows={count} faults={failures}");
Console.WriteLine($"Numbers.dll SHA256 {Convert.ToHexString(SHA256.HashData(dll))}");

// C# has no operator for ckfinite. In an isolated copy, replace only the
// one-byte conv.r4 after a verified floating div, retaining all IL offsets.
var original = typeof(NumberCases).GetMethod(nameof(NumberCases.NarrowRatio));
byte[] body = original.GetMethodBody().GetILAsByteArray();
byte[] expected = [0x02, 0x6c, 0x03, 0x6c, 0x5b, 0x6b, 0x69, 0x2a];
if (!body.SequenceEqual(expected)) throw new InvalidDataException(Convert.ToHexString(body));
using var pe = new PEReader(new MemoryStream(dll));
var definition = (MethodDefinitionHandle)MetadataTokens.Handle(original.MetadataToken);
int rva = pe.GetMetadataReader().GetMethodDefinition(definition).RelativeVirtualAddress;
var section = pe.PEHeaders.SectionHeaders[pe.PEHeaders.GetContainingSectionIndex(rva)];
int header = section.PointerToRawData + rva - section.VirtualAddress;
if (dll[header] != (body.Length << 2 | 2) || !dll.AsSpan(header + 1, body.Length).SequenceEqual(expected))
    throw new InvalidDataException("expected tiny body");
dll[header + 1 + 5] = 0xc3;
File.WriteAllBytes(args[1], dll);
var finite = Assembly.Load(dll).GetType(nameof(NumberCases), true).GetMethod(original.Name)
    .CreateDelegate<Func<int, int, int>>();
using var second = new StreamWriter(args[2]);
int nonfinite = 0;
foreach (int x in inputs)
foreach (int y in inputs)
{
    int value = 0, offset = -1;
    string reason = "-";
    try { value = finite(x, y); }
    catch (ArithmeticException e)
    {
        offset = 5;
        reason = e.GetType().FullName;
        ++nonfinite;
    }
    if ((y == 0) != (offset == 5)) throw new InvalidDataException("ckfinite did not execute");
    second.WriteLine($"{original.Name} {x} {y} {value} {offset} {reason}");
}
Console.WriteLine($"ckfinite exceptions={nonfinite} SHA256 {Convert.ToHexString(SHA256.HashData(dll))}");

// Negative input only. conv.r.un may not consume the floating quotient.
// Never load or execute the invalid image in the reference process.
dll[header + 1 + 5] = 0x76;
File.WriteAllBytes(args[3], dll);

// Maintain one reference state across calls and batches. A failed batch
// publishes no results and never invokes rows beyond the first failure.
using var ledger = new StreamWriter(args[4]);
int calls = 0;
void Invoke(Func<int, int, int> operation, params (int X, int Y)[] inputs)
{
    int failure = -1;
    int[] values = new int[inputs.Length];
    for (int i = 0; i < inputs.Length; ++i)
    {
        try { values[i] = operation(inputs[i].X, inputs[i].Y); }
        catch (DivideByZeroException)
        {
            failure = i;
            break;
        }
    }
    int site = failure < 0 ? -1 : TrapSite(operation.Method);
    if (failure >= 0 && site < 0) throw new InvalidDataException("missing division");
    ledger.WriteLine($"{operation.Method.Name} {inputs.Length} {failure} {site}");
    for (int i = 0; i < inputs.Length; ++i)
        ledger.WriteLine($"{inputs[i].X} {inputs[i].Y} {values[i]}");
    ++calls;
}
void Snapshot()
{
    Invoke(Ledger.Read, (0, 0), (1, 0), (2, 0), (3, 0), (4, 0), (5, 0), (6, 0), (7, 0), (8, 0));
}
Snapshot();
Invoke(Ledger.Set, (int.MinValue, 65537));
Snapshot();
Invoke(Ledger.Apply, (3, 1), (-7, 5), (65537, 19));
Invoke(Ledger.Read, (0, 0));
Snapshot();
Invoke(Ledger.Set, (5, -4), (12345, 67), (-9, 8));
Snapshot();
Invoke(Ledger.Apply, (2, 3), (17, 0), (int.MaxValue, 1));
Snapshot();
Invoke(Ledger.Apply, (-23, 0));
Snapshot();
Invoke(Ledger.Set, (0, -1));
Snapshot();
Invoke(Ledger.Set, (0, 0));
Snapshot();
Invoke(Ledger.Set, (5, 0));
Snapshot();
Invoke(Ledger.Address, (1, 0));
Invoke(Ledger.Address, (int.MaxValue, 0), (-17, 0), (int.MinValue, 0));
Snapshot();
Console.WriteLine($"Ledger calls={calls}");
