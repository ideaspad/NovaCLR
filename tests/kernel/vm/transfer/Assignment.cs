using System;
using System.Collections.Generic;

namespace Unrelated;

public static class Transfer
{
    private sealed class Payload { public int Id; }
    private sealed class Other { }
    private struct Cell<T> { public T Item; public int Index; }
    private struct Envelope<T> { public int Count; public Cell<T> Record; }

    public static int Up(int x)
    {
        var a = new Payload[2];
        var b = new object[3];
        a[1] = new Payload { Id = x };
        b[0] = new Other();
        b[2] = new Other();
        Array.Copy(a, b, 2);
        a[1].Id += 3;
        GC.Collect();
        return b[0] == null && b[2] is Other ? ((Payload)b[1]).Id : -42;
    }

    public static int Down(int x)
    {
        var a = new object[3];
        var b = new Payload[3];
        a[1] = new Payload { Id = x };
        b[1] = new Payload { Id = 7 };
        Array.Copy(a, 1, b, 0, 2);
        a[1] = null;
        GC.Collect();
        return b[1] == null ? b[0].Id : -42;
    }

    public static int DownAligned(int x)
    {
        var a = new object[3];
        var b = new Payload[3];
        a[1] = new Payload { Id = x };
        b[0] = new Payload { Id = 9 };
        b[2] = new Payload { Id = 2 };
        Array.Copy(a, 1, b, 1, 2);
        a[1] = null;
        GC.Collect();
        return b[2] == null ? b[1].Id + b[0].Id : -42;
    }

    public static int Partial(int x)
    {
        var a = new object[2];
        var b = new Payload[2];
        a[0] = new Payload { Id = x };
        a[1] = new Other();
        b[1] = new Payload { Id = 4 };
        try { Array.Copy(a, b, 2); }
        catch (InvalidCastException)
        {
            GC.Collect();
            return b[0].Id + b[1].Id;
        }
        return -42;
    }

    public static int Mismatch(int x)
    {
        var a = new Other[1];
        var b = new Payload[1];
        b[0] = new Payload { Id = x };
        try { Array.Copy(a, b, 0); }
        catch (ArrayTypeMismatchException) { return b[0].Id; }
        return -42;
    }

    public static int Reliable(int x)
    {
        var a = new object[2];
        var b = new Payload[2];
        a[0] = new Payload { Id = 5 };
        a[1] = new Other();
        b[0] = new Payload { Id = x };
        try { Array.ConstrainedCopy(a, 0, b, 0, 2); }
        catch (ArrayTypeMismatchException) { return b[0].Id; }
        return -42;
    }

    public static int GrowNested(int x)
    {
        var list = new List<Envelope<Payload>>();
        for (int i = 0; i < 5; ++i)
            list.Add(new Envelope<Payload> { Count = i + 2,
                Record = new Cell<Payload> { Index = i + 4, Item = new Payload { Id = x + i } } });
        GC.Collect();
        return list[0].Record.Item.Id + list[3].Record.Index + list[4].Count + list.Count;
    }

    private interface ITag { }
    private sealed class Marker : ITag { }

    public static int InterfaceCast(int x)
    {
        var a = new ITag[2];
        var b = new Payload[2];
        a[1] = new Marker();
        b[0] = new Payload { Id = 11 };
        b[1] = new Payload { Id = x };
        try { Array.Copy(a, b, 2); }
        catch (InvalidCastException)
        {
            GC.Collect();
            return b[0] == null ? b[1].Id : -42;
        }
        return -42;
    }

    public static int ResizeReference(int x)
    {
        var data = new Payload[4];
        data[0] = new Payload { Id = x };
        data[3] = new Payload { Id = 13 };
        var original = data;
        Array.Resize(ref data, 8);
        original[0].Id += 2;
        original[3] = null;
        GC.Collect();
        return data[7] == null ? data[0].Id + data[3].Id + data.Length : -42;
    }

    public static int ResizeNested(int x)
    {
        var data = new Envelope<Payload>[1025];
        data[0].Record.Item = new Payload { Id = x };
        data[1024].Record.Index = 7;
        data[1024].Record.Item = new Payload { Id = 5 };
        data[1024].Count = 17;
        var original = data;
        Array.Resize(ref data, 2048);
        original[0].Record.Item = null;
        original[1024].Count = 1;
        GC.Collect();
        return data[2047].Record.Item == null ? data[0].Record.Item.Id + data[1024].Record.Item.Id +
            data[1024].Record.Index + data[1024].Count : -42;
    }
}
