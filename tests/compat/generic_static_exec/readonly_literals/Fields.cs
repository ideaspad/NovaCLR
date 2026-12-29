namespace Shared;

public static class Counter
{
    public static int Attempts;
    public static int Starts;
}

public static class Fields
{
#if OTHER
    public const int Inline = -6;
    public static readonly int Seed = 301;
    public static readonly long Limit = 0x123456789L;
    public static readonly string Label = "right";
#else
    public const int Inline = 17;
    public static readonly int Seed = 43;
    public static readonly long Limit = 0xABCDEF012L;
    public static readonly string Label = "left";
#endif
    public static readonly int Frozen;
    public static readonly sbyte SignedByte;
    public static readonly byte UnsignedByte;
    public static readonly short SignedWord;
    public static readonly ushort UnsignedWord;
    public static readonly uint Unsigned;
    public static readonly bool Flag;

    static Fields()
    {
        Frozen = Seed + ++Counter.Starts;
        SignedByte = (sbyte)(Frozen + 128);
        UnsignedByte = (byte)(Frozen + 128);
        SignedWord = (short)(Frozen + 32768);
        UnsignedWord = (ushort)(Frozen + 32768);
        Unsigned = (uint)(-Frozen);
        Flag = Frozen > 100;
    }
}

// The client is compiled against real storage, then run with two different
// builds of the same dependency. Literal fields have no such storage.
public static class Revision
{
#if LITERAL
    public const int Number = 1987;
    public const long Wide = 0x123456789AB;
    public const string Label = "constant";
    public const char Marker = 'c';
    public const string Empty = null;
    public const int Mutable = 37;
#else
    public static readonly int Number = 115;
    public static readonly long Wide = 0x123456789AB;
    public static readonly string Label = "constant";
    public static readonly char Marker = 'c';
    public static readonly string Empty = null;
    public static int Mutable = 37;
#endif

    public static readonly int Next;

    static Revision()
    {
        Next = 60 + ++Counter.Attempts;
    }
}
