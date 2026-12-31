using System;
using System.Runtime.InteropServices;

namespace SequentialCases;

[StructLayout(LayoutKind.Sequential, Pack = 1)]
public class Prefix<T>
{
    public byte Tag;
    public T Value;
    public byte Tail;
}

[StructLayout(LayoutKind.Sequential)]
public class Detail<T> : Prefix<T>
{
    public byte Sub;
    public long Duration;
    public int Amount;
}

[StructLayout(LayoutKind.Sequential, Pack = 2)]
public class More<T> : Detail<T>
{
    public byte First;
    public int Last;
}

[StructLayout(LayoutKind.Sequential)]
public struct Row<T>
{
    public byte Tag;
    public T Data;
    public long Clock;
}

[StructLayout(LayoutKind.Sequential, Pack = 2)]
public struct Packed<T>
{
    public byte Prefix;
    public T Item;
    public byte Last;
}

public static class Calls
{
    public static int Plain(int x)
    {
        var p = new More<int> { Tag = 1, Value = x, Tail = 2, Sub = 3, Amount = 4, First = 5, Last = 6 };
        Prefix<int> alias = p;
        GC.Collect();
        return alias.Value + p.Tail + p.Tag + p.Sub + p.Amount + p.Last + p.First;
    }

    public static int Roots(int x)
    {
        var p = new More<object> { Tag = 11, Value = new Prefix<int> { Value = x }, Sub = 12, Amount = 13 };
        var rows = new Row<object>[3];
        rows[1].Data = p;
        rows[2].Data = new Prefix<int> { Value = 41 };
        GC.Collect();
        var retained = (More<object>)rows[1].Data;
        return ((Prefix<int>)retained.Value).Value + retained.Sub + retained.Amount + retained.Tag +
               ((Prefix<int>)rows[2].Data).Value;
    }
}
