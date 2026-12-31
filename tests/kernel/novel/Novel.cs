using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Unrelated;

public static class Exercises
{
    [StructLayout(LayoutKind.Explicit, Size = 24)]
    private struct Sparse
    {
        [FieldOffset(16)] public int High;
        [FieldOffset(4)] public int Low;
    }

    public static int Spacing(int x)
    {
        var values = new Sparse[2];
        values[0].High = x;
        values[1].Low = x + 3;
        return 10 * values[0].High + values[1].Low + values[1].High;
    }

    private sealed class Beacon
    {
        public int Weight;
        public int Rank;
    }

    private struct Contents
    {
        public int Delta;
        public Beacon Link;
    }

    private struct Packet
    {
        public int Head;
        public Contents Payload;
    }

    private static int Inspect(ref Beacon location)
    {
        GC.Collect();
        return 2 * location.Weight + location.Rank;
    }

    public static int Nested(int x)
    {
        var packets = new Packet[3];
        packets[2].Payload.Link = new Beacon { Weight = x, Rank = 7 };
        return Inspect(ref packets[2].Payload.Link);
    }

    public static int Snapshot(int x)
    {
        var values = new Packet[2];
        values[0].Head = 5;
        values[0].Payload.Link = new Beacon { Weight = x, Rank = 2 };
        values[1] = values[0];
        values[0].Head = 9;
        values[0].Payload.Link.Weight += 3;
        values[0].Payload.Link = null;
        GC.Collect();
        return 10 * values[1].Head + values[1].Payload.Link.Weight;
    }

    private interface IAlter
    {
        int Change(int n);
    }

    private sealed class Raise : IAlter
    {
        public int Change(int n) => n + 17;
    }

    private sealed class Lower : IAlter
    {
        public int Change(int n) => n - 5;
    }

    private static int Via(IAlter target, int n) => target.Change(n);

    public static int Alternate(int x)
    {
        var a = new Raise();
        return 100 * Via(a, x) + 10 * Via(new Lower(), x) + Via(a, x);
    }

    private static int path;

    private static int Inner(int n)
    {
        try
        {
            path = 1;
            return checked(n + 2);
        }
        finally
        {
            path = 10 * path + 2;
        }
    }

    public static int Search(int x)
    {
        path = 0;
        try
        {
            return Inner(x) + path;
        }
        catch (OverflowException) when (path == 1)
        {
            return 10 * path + 3;
        }
        catch (OverflowException)
        {
            return -5;
        }
    }

    public static int Range(int x)
    {
        var cells = new Contents[5];
        var value = new Contents { Delta = 7, Link = new Beacon { Weight = x, Rank = 3 } };
        Array.Fill(cells, value, 1, 3);
        cells[1].Link.Weight += 4;
        cells[2].Delta = 11;
        if (cells[0].Link != null || cells[4].Link != null) return -1;
        if (cells[1].Link != cells[3].Link) return -2;
        return cells[3].Link.Weight + cells[1].Delta + cells[2].Delta;
    }

    public static int Walk(int x)
    {
        ICollection<Contents> values = new List<Contents>();
        values.Add(new Contents { Delta = 2, Link = new Beacon { Weight = x, Rank = 3 } });
        values.Add(new Contents { Delta = 5, Link = new Beacon { Weight = 7, Rank = 1 } });
        int result = values.Count;
        foreach (var value in values)
            result = 10 * result + value.Delta + value.Link.Weight;
        return result;
    }
}
