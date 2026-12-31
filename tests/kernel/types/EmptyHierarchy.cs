using System;
using System.Runtime.InteropServices;

namespace EmptyHierarchy;

public struct Stamp<T>
{
    public static int Count;
    static Stamp() { Count++; }
    public int Add(int x) => x + Count;
}

[StructLayout(LayoutKind.Sequential, Size = 3)]
public struct Larger<T> { }

public struct Container
{
    public byte Label;
    public Stamp<object> Empty;
    public byte End;
}

public struct Catalog
{
    public Stamp<int> Int;
    public Stamp<object> Object;
    public Stamp<Stamp<string>> Nested;
    public Larger<string> Wide;
    public Container Container;
}

public static class Cases
{
    public static int Probe(int x)
    {
        var values = new Stamp<object>[3];
        object boxed = values[1];
        values[2] = (Stamp<object>)boxed;
        var record = new Container { Label = 1, Empty = values[2], End = 4 };
        GC.Collect();
        return x + record.Label + record.End + values.Length;
    }
}
