using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

if (Environment.Version.Major != 10 || !BitConverter.IsLittleEndian)
    throw new InvalidOperationException("Requires little-endian .NET 10");
CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
if (Marshal.SizeOf<Sample>() != 36 || Marshal.SizeOf<SampleView>() != 36 || Marshal.SizeOf<Odd>() != 13 ||
    Marshal.OffsetOf<Sample>("Ticks") != 4 || Marshal.OffsetOf<Sample>("Weight") != 12 ||
    Marshal.OffsetOf<Sample>("Total") != 16 || Marshal.OffsetOf<Sample>("Mask") != 24 ||
    Marshal.OffsetOf<Sample>("Fence") != 32 || Marshal.OffsetOf<Odd>("Real") != 1)
    throw new InvalidDataException("unexpected value layout");

var codes = typeof(OpCodes).GetFields(BindingFlags.Public | BindingFlags.Static)
    .Select(f => (OpCode)f.GetValue(null)).ToDictionary(op => unchecked((ushort)op.Value));
var operations = new HashSet<ushort>();
var loads = new HashSet<Type>();
var stores = new HashSet<Type>();
var objectLoads = new HashSet<FieldInfo>();
var objectStores = new HashSet<FieldInfo>();

// Record real instruction offsets. Do not search for an opcode inside an operand.
int Inspect(MethodBase method)
{
    int site = -1;
    var il = method.GetMethodBody().GetILAsByteArray();
    for (int pc = 0; pc < il.Length;)
    {
        int offset = pc;
        ushort op = il[pc++];
        if (op == 0xfe) op = (ushort)(0xfe00 | il[pc++]);
        operations.Add(op);
        bool trap = op == 0xb7 || op == 0x5b;
        if (op is 0x7b or 0x7c or 0x7d)
        {
            var field = method.Module.ResolveField(BitConverter.ToInt32(il, pc));
            bool addressCase = method.DeclaringType == typeof(WideAddressCases);
            if (op == 0x7c)
            {
                if (addressCase) trap = true;
                else if (field.FieldType != typeof(Sample)) throw new InvalidDataException(field.Name);
            }
            else if (field.DeclaringType == typeof(WideObject) || field.DeclaringType == typeof(WideParent))
            {
                if (!addressCase) (op == 0x7b ? objectLoads : objectStores).Add(field);
                trap = (method.Name == nameof(WideCases.ObjectReadNull) && op == 0x7b) ||
                       (method.Name == nameof(WideCases.ObjectWriteNull) && op == 0x7d);
            }
            else if (!addressCase) (op == 0x7b ? loads : stores).Add(field.FieldType);
        }
        if (trap)
        {
            if (site >= 0) throw new InvalidDataException("ambiguous trap site");
            site = offset;
        }
        pc += codes[op].OperandType switch
        {
            OperandType.InlineNone => 0,
            OperandType.ShortInlineI or OperandType.ShortInlineVar or OperandType.ShortInlineBrTarget => 1,
            OperandType.InlineVar => 2,
            OperandType.InlineI or OperandType.InlineBrTarget or OperandType.InlineField or
            OperandType.InlineMethod or OperandType.InlineType or OperandType.ShortInlineR => 4,
            OperandType.InlineR or OperandType.InlineI8 => 8,
            _ => throw new InvalidDataException(codes[op].Name)
        };
        if (pc > il.Length) throw new InvalidDataException(method.Name);
    }
    return site;
}

int[] inputs = [
    int.MinValue, int.MinValue + 1, -16777217, -65536, -129, -2, -1, 0, 1, 2,
    7, 255, 65535, 16777217, 0x12345678, 0x55555555, int.MaxValue - 1, int.MaxValue
];
using var output = new StreamWriter(args[0]);
int rows = 0, failures = 0, methods = 0;
Inspect(typeof(Sample).GetConstructors().Single());
Inspect(typeof(Sample).GetMethod(nameof(Sample.Advance)));
foreach (var owner in new[] { typeof(WideCases), typeof(WideAddressCases) })
foreach (var method in owner.GetMethods(BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static))
{
    bool address = owner == typeof(WideAddressCases);
    if (address && !method.IsPublic) continue;
    int site = Inspect(method);
    if (address && site < 0) throw new InvalidDataException("missing field address");
    if (!method.IsPublic) continue;
    var run = method.CreateDelegate<Func<int, int, int>>();
    output.WriteLine($"{method.Name} {inputs.Length * inputs.Length} {(address ? 1 : 0)}");
    ++methods;
    foreach (int x in inputs)
    foreach (int y in inputs)
    {
        int result = 0, offset = -1;
        string reason = "-";
        try { result = run(x, y); }
        catch (Exception e) when (e is ArithmeticException or NullReferenceException)
        {
            if (site < 0) throw;
            reason = e.GetType().FullName;
            offset = site;
            ++failures;
        }
        output.WriteLine($"{x} {y} {result} {offset} {reason}");
        ++rows;
    }
}
foreach (Type type in new[] { typeof(long), typeof(ulong), typeof(float), typeof(double), typeof(Sample) })
    if (!loads.Contains(type) || !stores.Contains(type))
        throw new InvalidDataException($"missing field access for {type}");
foreach (Type owner in new[] { typeof(WideParent), typeof(WideObject) })
foreach (var field in owner.GetFields(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
    if (!objectLoads.Contains(field) || !objectStores.Contains(field))
        throw new InvalidDataException($"missing field access for {owner}.{field.Name}");
foreach (ushort op in new ushort[] { 0x73, 0x7b, 0x7c, 0x7d, 0x8c, 0xa5, 0xfe15, 0xfe1c })
    if (!operations.Contains(op)) throw new InvalidDataException($"missing opcode {op:x}");
var bytes = File.ReadAllBytes(typeof(WideCases).Assembly.Location);
Console.WriteLine($".NET {Environment.Version} methods={methods} rows={rows} faults={failures}");
Console.WriteLine($"WideStruct.dll SHA256 {Convert.ToHexString(SHA256.HashData(bytes))}");
