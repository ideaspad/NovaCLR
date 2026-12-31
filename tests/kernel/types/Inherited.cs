using System;
using System.Runtime.InteropServices;

namespace Width;

public class Header
{
    public byte Lead;
    public object Root;
}

public class Middle : Header { }

[StructLayout(LayoutKind.Sequential)]
public class SequentialBase
{
    public int Number;
    public byte Flag;
}

public class SequentialChild : SequentialBase
{
    public byte Extra;
}

public class WordBase
{
    public object Root;
}

public class WideChild : WordBase
{
    public long Bits;
    public object Target;
    public byte End;
}

public struct Pair
{
    public byte Flag;
    public object Left, Right;
}

public class Record : Middle
{
    public object A;
    public long Bits;
    public int Number;
    public ushort Code;
    public byte Tag, End;
    public Pair Tail;
    public object B;
}

public class Leaf : Record
{
    public byte Last;
    public nint Extra;
    public object Only;
}

public class Small : Header
{
    public short Code;
    public object Target;
}

public class ByteRun : Header
{
    public object Target;
    public byte B1, B2, B3, B4, B5, B6, B7, B8;
}

[StructLayout(LayoutKind.Explicit, Size = 16)]
public struct Cell
{
    [FieldOffset(0)] public object Root;
    [FieldOffset(8)] public int Number;
    [FieldOffset(9)] public byte Overlap;
}

public class Container : Header
{
    public Cell Value;
    public short Code;
    public byte Tag;
}

public static class Work
{
    public static int Alias(int x)
    {
        var child = new Container { Lead = 5, Code = 31, Tag = 2 };
        Header parent = child;
        parent.Root = new Header { Lead = 9 };
        child.Value.Root = new Header { Lead = 12 };
        child.Value.Number = x;
        child.Value.Overlap = 4;
        GC.Collect();
        return child.Value.Number + child.Tag + parent.Lead + child.Code +
               ((Header)child.Root).Lead + ((Header)child.Value.Root).Lead;
    }

    public static int Check(int x)
    {
        var p = new Leaf { Lead = 13, Number = x, Code = 7, Tag = 3, End = 9, Last = 14 };
        p.Root = new Header { Lead = 11 };
        p.A = new Header { Lead = 10 };
        p.B = new Header { Lead = 8 };
        p.Tail.Left = new Header { Lead = 6 };
        p.Tail.Right = new Header { Lead = 4 };
        p.Only = new Header { Lead = 2 };
        p.Tail.Flag = 1;
        GC.Collect();
        return p.Lead + p.Number + p.Code + p.Tag + p.End + p.Last + p.Tail.Flag +
               ((Header)p.Root).Lead + ((Header)p.A).Lead + ((Header)p.B).Lead +
               ((Header)p.Tail.Left).Lead + ((Header)p.Tail.Right).Lead + ((Header)p.Only).Lead;
    }
}
