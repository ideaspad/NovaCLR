using System.Runtime.InteropServices;

public struct Empty { }

[StructLayout(LayoutKind.Sequential)]
public struct Natural
{
    public byte Tag;
    public int Value;
    public short Tail;
    public static int Ignored;
}

[StructLayout(LayoutKind.Sequential, Pack = 1)]
public struct PackedOne
{
    public byte Tag;
    public int Value;
    public short Tail;
}

[StructLayout(LayoutKind.Sequential, Pack = 2)]
public struct PackedTwo
{
    public byte Tag;
    public int Value;
    public short Tail;
}

[StructLayout(LayoutKind.Explicit, Pack = 1, Size = 13)]
public struct Explicit
{
    [FieldOffset(0)] public int Word;
    [FieldOffset(0)] public short Low;
    [FieldOffset(7)] public int Unaligned;
}

[StructLayout(LayoutKind.Sequential, Pack = 2)]
public struct Nested
{
    public ushort Header;
    public PackedOne Payload;
    public Natural Block;
    public byte End;
}

public struct WithEmpty
{
    public byte Before;
    public Empty Middle;
    public byte After;
}

public struct Pair { public int A, B; }
public struct Triple { public int A, B, C; }
public struct Quad { public int A, B, C, D; }

public static unsafe class SizeCases
{
    public static int EmptySize() => sizeof(Empty);
    public static int NaturalSize() => sizeof(Natural);
    public static int PackedOneSize() => sizeof(PackedOne);
    public static int PackedTwoSize() => sizeof(PackedTwo);
    public static int ExplicitSize() => sizeof(Explicit);
    public static int NestedSize() => sizeof(Nested);
    public static int WithEmptySize() => sizeof(WithEmpty);
    public static int PairSize() => sizeof(Pair);
    public static int TripleSize() => sizeof(Triple);
    public static int QuadSize() => sizeof(Quad);
    public static int ByteTupleSize() => sizeof((byte, byte));
    public static int PairTupleSize() => sizeof((int, int));
    public static int TripleTupleSize() => sizeof((int, int, int));
    public static int LongTupleSize() => sizeof((long, long));
}
