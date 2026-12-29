using System.Globalization;
using System.Reflection;
using System.Reflection.Emit;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Environment.Version.Major != 10 || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException("Requires little-endian .NET 10");

var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)!).ToDictionary(op => (ushort)op.Value);
byte[] signature = [0, 1, 8, 8];
byte[] pointer = [0x1b, .. signature];

void CheckBody(MethodInfo method)
{
    var body = method.GetMethodBody()!;
    var il = body.GetILAsByteArray()!;
    var locals = method.Module.ResolveSignature(body.LocalSignatureMetadataToken);
    Console.WriteLine($"{method.Name} {method.MetadataToken:X8} locals={Convert.ToHexString(locals)} IL={Convert.ToHexString(il)}");
    var pointers = new HashSet<int>();
    if (locals[0] != 7 || locals[1] != body.LocalVariables.Count)
        throw new InvalidDataException("Expected a small local signature");
    int offset = 2;
    for (int slot = 0; slot < locals[1]; slot++)
    {
        if (locals.AsSpan(offset).StartsWith(pointer))
        {
            pointers.Add(slot);
            offset += pointer.Length;
        }
        else if (locals[offset++] != 8)
            throw new InvalidDataException($"Unexpected local {slot}");
    }
    if (offset != locals.Length || pointers.Count == 0)
        throw new InvalidDataException("Missing function pointer local");
    int calls = 0, branches = 0, loads = 0, stores = 0;
    var targets = new HashSet<int>();
    for (int pc = 0; pc < il.Length;)
    {
        var op = codes[il[pc] == 0xfe ? (ushort)(0xfe00 | il[pc + 1]) : il[pc]];
        pc += op.Size;
        int width = op.OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or OperandType.ShortInlineVar => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineI or OperandType.InlineMethod or OperandType.InlineSig or OperandType.InlineBrTarget => 4,
            _ => throw new InvalidDataException($"Unexpected opcode {op}")
        };
        if (pc + width > il.Length)
            throw new InvalidDataException("Truncated IL");
        if (op.FlowControl == FlowControl.Cond_Branch)
            ++branches;
        if (op == OpCodes.Ldftn)
        {
            int token = BitConverter.ToInt32(il, pc);
            var target = method.Module.ResolveMethod(token)!;
            if (token >> 24 != 6 || !target.IsStatic || target.Module != method.Module ||
                !method.Module.ResolveSignature(token).SequenceEqual(signature))
                throw new InvalidDataException("Wrong static target");
            targets.Add(token);
        }
        if (op == OpCodes.Calli)
        {
            int token = BitConverter.ToInt32(il, pc);
            if (token >> 24 != 0x11 || !method.Module.ResolveSignature(token).SequenceEqual(signature))
                throw new InvalidDataException("Wrong standalone call signature");
            ++calls;
        }
        int slot = op.Value switch
        {
            >= 0x06 and <= 0x0d => (op.Value - 6) % 4,
            0x11 or 0x13 => il[pc],
            _ => -1
        };
        if (pointers.Contains(slot))
        {
            if (op.Value is >= 0x06 and <= 0x09 or 0x11)
                ++loads;
            else
                ++stores;
        }
        pc += width;
    }
    int expectedCalls = method.Name switch
    {
        nameof(PointerCases.Reuse) => 3,
        nameof(PointerCases.Copy) => 2,
        _ => 1
    };
    if (targets.Count != 2 || branches == 0 || loads == 0 || stores == 0 || calls != expectedCalls)
        throw new InvalidDataException($"Expected conditional ldftn, stloc, ldloc and calli in {method.Name}");
    Console.WriteLine($"  ptrLocals={pointers.Count} stores={stores} loads={loads} calli={calls}");
}

static int Left(int x) => unchecked(x * 5 + 17);
static int Right(int x) => unchecked(11 - x * 3);
var quotient = typeof(PointerCases).GetMethod("Quotient", BindingFlags.Static | BindingFlags.NonPublic)!;
if (quotient.MetadataToken != 0x06000003 ||
    !quotient.GetMethodBody()!.GetILAsByteArray()!.SequenceEqual(Convert.FromHexString("20DB020000025B2A")))
    throw new InvalidDataException("Review Quotient's expected diagnostic token and division offset");
var cases = new (Func<int, int> Invoke, Func<int, int> Expected)[] {
    (PointerCases.Select, x => x < 0 ? Left(x) : Right(x)),
    (PointerCases.Reuse, x => unchecked((x & 1) == 0 ? Left(Left(x)) + Left(x) : Right(Left(x)) + Right(x))),
    (PointerCases.Copy, x => x < 0 ? Right(Left(x)) : Left(Right(x))),
    (PointerCases.Divide, x => x < 0 ? Right(x) : 731 / x)
};
using var rows = new StreamWriter("reference.tsv");
foreach (var test in cases)
{
    CheckBody(test.Invoke.Method);
    foreach (int x in new[] { int.MinValue, -37, -2, -1, 0, 1, 2, 5, int.MaxValue })
    {
        if (test.Invoke.Method.Name == nameof(PointerCases.Divide) && x == 0)
        {
            try
            {
                test.Invoke(x);
                throw new InvalidDataException("Missing DivideByZeroException");
            }
            catch (DivideByZeroException)
            {
                rows.WriteLine($"Divide\t{x}\t0\t6");
                continue;
            }
        }
        int result = test.Invoke(x);
        if (result != test.Expected(x))
            throw new InvalidDataException($"Wrong reference result at {test.Invoke.Method.Name}({x})");
        rows.WriteLine($"{test.Invoke.Method.Name}\t{x}\t{result}\t0");
    }
}
Rejected.Write();
Console.WriteLine($".NET {Environment.Version} pointer local reference OK");
