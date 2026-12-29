using System.Buffers.Binary;
using System.Reflection;
using System.Reflection.Emit;

sealed class OpcodeCount(int code)
{
    public string Encoding { get; } = code.ToString(code < 256 ? "X2" : "X4");
    public int Count { get; private set; }
    public int Methods { get; private set; }
    private int lastMethod;

    // Reviewed against the scalar Decoder::next in src/ir/program.cpp. This is
    // a syntax comparison only. For example, most call targets are ineligible.
    public bool InScalarDecoder { get; } = code is
        0 or >= 0x02 and <= 0x0e or 0x10 or 0x11 or 0x13 or
        >= 0x15 and <= 0x20 or 0x25 or 0x26 or 0x28 or >= 0x2a and <= 0x45 or
        >= 0x58 and <= 0x69 or 0x6d or >= 0x82 and <= 0x84 or >= 0x86 and <= 0x88 or
        >= 0xb3 and <= 0xb8 or 0xd1 or 0xd2 or >= 0xd6 and <= 0xdb or
        >= 0xfe01 and <= 0xfe05 or 0xfe09 or 0xfe0b or 0xfe0c or 0xfe0e;

    public void Record(int method)
    {
        ++Count;
        if (lastMethod != method)
        {
            ++Methods;
            lastMethod = method;
        }
    }
}

sealed class Inventory
{
    private static readonly Dictionary<int, OpCode> Codes = typeof(OpCodes)
        .GetFields(BindingFlags.Static | BindingFlags.Public)
        .Where(f => f.FieldType == typeof(OpCode))
        .Select(f => (OpCode)f.GetValue(null)!)
        .Where(op => op.OpCodeType != OpCodeType.Nternal)
        .ToDictionary(op => op.Value & 0xffff);

    public SortedDictionary<string, OpcodeCount> OpCodes { get; } = new(StringComparer.Ordinal);
    public int Instructions { get; private set; }
    public int Bodies { get; private set; }
    public int OutsideScalarMethods { get; private set; }
    public long Bytes { get; private set; }

    public void Read(ReadOnlySpan<byte> il)
    {
        ++Bodies;
        Bytes += il.Length;
        bool outside = false;
        int pos = 0;
        while (pos < il.Length)
        {
            int start = pos;
            int code = il[pos++];
            if (code == 0xfe && pos < il.Length)
            {
                code = 0xfe00 | il[pos++];
            }
            if (!Codes.TryGetValue(code, out var op))
            {
                throw new BadImageFormatException($"IL_{start:X4} unknown opcode 0x{code:X2}");
            }
            int size = op.OperandType switch
            {
                OperandType.InlineNone => 0,
                OperandType.ShortInlineBrTarget or OperandType.ShortInlineI or
                    OperandType.ShortInlineVar => 1,
                OperandType.InlineVar => 2,
                OperandType.InlineBrTarget or OperandType.InlineField or OperandType.InlineI or
                    OperandType.InlineMethod or OperandType.InlineSig or OperandType.InlineString or
                    OperandType.InlineTok or OperandType.InlineType or OperandType.ShortInlineR => 4,
                OperandType.InlineI8 or OperandType.InlineR => 8,
                OperandType.InlineSwitch => SwitchSize(il[pos..], start),
                _ => throw new BadImageFormatException($"IL_{start:X4} unknown operand type")
            };
            if (size > il.Length - pos)
            {
                throw new BadImageFormatException($"IL_{start:X4} truncated {op.Name}");
            }
            pos += size;
            ++Instructions;
            if (!OpCodes.TryGetValue(op.Name!, out var count))
            {
                count = new OpcodeCount(code);
                OpCodes.Add(op.Name!, count);
            }
            count.Record(Bodies);
            outside |= !count.InScalarDecoder;
        }
        if (outside)
        {
            ++OutsideScalarMethods;
        }
    }

    private static int SwitchSize(ReadOnlySpan<byte> operand, int start)
    {
        if (!BinaryPrimitives.TryReadUInt32LittleEndian(operand, out uint count) ||
            count > (operand.Length - 4) / 4)
        {
            throw new BadImageFormatException($"IL_{start:X4} invalid switch table");
        }
        return 4 + (int)count * 4;
    }
}
