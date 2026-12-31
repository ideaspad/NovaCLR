using System;

namespace Transit;

public static class Cases
{
    public sealed class Node { public int Code; }
    private struct Cell<T> { public T Value; public int Tag; }
    public struct Links { public Node First; public Node Last; }
    public struct Nested { public Links Both; public long Data; }

    private static int ClearNodes(int x, int n)
    {
        var data = new Cell<Node>[n + 2];
        var a = new Node { Code = x };
        var b = new Node { Code = x + 5 };
        for (int i = 0; i < data.Length; ++i)
        {
            data[i].Value = i == 0 ? a : b;
            data[i].Tag = 11 + i;
        }
        new Span<Cell<Node>>(data, 1, n).Clear();
        GC.Collect();
        for (int i = 1; i <= n; ++i)
            if (data[i].Value != null || data[i].Tag != 0) return -101;
        if (data[0].Value != a || data[n + 1].Value != b) return -102;
        return data[0].Value.Code + data[0].Tag + data[n + 1].Tag;
    }

    public static int Four(int x) => ClearNodes(x, 2);
    public static int Eight(int x) => ClearNodes(x, 4);
    public static int Ten(int x) => ClearNodes(x, 5);

    public static int Numeric(int x)
    {
        var data = new Cell<int>[7];
        for (int i = 0; i < data.Length; ++i)
        {
            data[i].Value = i + x;
            data[i].Tag = i + 2;
        }
        new Span<Cell<int>>(data, 1, 5).Clear();
        GC.Collect();
        for (int i = 1; i <= 5; ++i)
            if (data[i].Value != 0 || data[i].Tag != 0) return -103;
        return data[0].Value + data[6].Tag;
    }

    public static int RecursiveFields(int x)
    {
        var data = new Nested[5];
        var a = new Node { Code = x };
        var b = new Node { Code = x + 5 };
        for (int i = 0; i < data.Length; ++i)
        {
            data[i].Both.First = a;
            data[i].Both.Last = b;
            data[i].Data = 0x101010101L + i;
        }
        new Span<Nested>(data, 1, 3).Clear();
        GC.Collect();
        for (int i = 1; i <= 3; ++i)
            if (data[i].Both.First != null || data[i].Both.Last != null || data[i].Data != 0)
                return -104;
        if (data[0].Both.First != a || data[4].Both.Last != b) return -105;
        return data[4].Both.Last.Code + (int)(data[4].Data - data[0].Data);
    }

    public static int Empty(int x)
    {
        Span<Cell<Node>> empty = default;
        empty.Clear();
        return x + empty.Length;
    }

    public static int Left(int x) => Shift(x, 1, 0);
    public static int Right(int x) => Shift(x, 0, 1);

    // Three batches for 2,051 pairs, with non-null markers on both sides
    // of every boundary. The observer also checks the intervening slots.
    private static int Shift(int x, int source, int target)
    {
        var items = new Links[2052];
        var first = new Node { Code = x };
        var last = new Node { Code = x + 1 };
        items[source].First = first;
        items[source + 2].Last = last;
        items[source + 3].First = first;
        items[source + 1023].Last = first;
        items[source + 1024].First = last;
        items[source + 1026].Last = last;
        items[source + 1027].First = first;
        items[source + 2047].Last = last;
        items[source + 2048].First = first;
        items[source + 2050].Last = last;
        Array.Copy(items, source, items, target, 2051);
        GC.Collect();
        if (items[target].First != first || items[target + 2].Last != last ||
            items[target + 3].First != first || items[target + 1023].Last != first ||
            items[target + 1024].First != last || items[target + 1026].Last != last ||
            items[target + 1027].First != first || items[target + 2047].Last != last ||
            items[target + 2048].First != first || items[target + 2050].Last != last)
            return -106;
        items[target + 2050].Last.Code += 7;
        return items[target + 1024].First.Code + target;
    }

    public struct Numbers { public long First; public long Last; public long Data; }

    // 1,367 three-word elements force partial elements at both 16 KiB
    // boundaries. The positions differ between forward and backward copies.
    public static int SplitLeft(int x) => Split(x, 1, 0);
    public static int SplitRight(int x) => Split(x, 0, 1);

    private static int Split(int x, int from, int to)
    {
        var items = new Nested[1368];
        var first = new Node { Code = x };
        var last = new Node { Code = x + 1 };
        Mark(items, from, first, last, 13);
        Mark(items, from + 1, last, first, 17);
        Mark(items, from + 682, first, last, 19);
        Mark(items, from + 684, last, first, 23);
        Mark(items, from + 1365, first, last, 29);
        Mark(items, from + 1366, last, first, 31);
        Array.Copy(items, from, items, to, 1367);
        GC.Collect();
        if (items[to].Both.Last != last || items[to + 1].Both.First != last ||
            items[to + 682].Both.First != first || items[to + 682].Both.Last != last ||
            items[to + 684].Both.First != last || items[to + 684].Both.Last != first ||
            items[to + 1365].Both.Last != last || items[to + 1366].Both.First != last)
            return -107;
        return items[to + 684].Both.Last.Code + (int)items[to + 682].Data;
    }

    private static void Mark(Nested[] items, int index, Node first, Node last, long data)
    {
        items[index].Both.First = first;
        items[index].Both.Last = last;
        items[index].Data = data;
    }

    public static int PureLeft(int x) => Pure(x, 1, 0);
    public static int PureRight(int x) => Pure(x, 0, 1);

    private static int Pure(int x, int from, int to)
    {
        var items = new Numbers[1368];
        items[from].First = x;
        items[from + 1].Last = x + 1;
        items[from + 682].First = 0x212121212L;
        items[from + 682].Last = 0x303030303L;
        items[from + 682].Data = 0x121212121L;
        items[from + 684].First = 7;
        items[from + 684].Last = 11;
        items[from + 1365].Data = 17;
        items[from + 1366].Last = x + 3;
        Array.Copy(items, from, items, to, 1367);
        GC.Collect();
        if (items[to].First != x || items[to + 1].Last != x + 1 ||
            items[to + 682].First != 0x212121212L || items[to + 682].Last != 0x303030303L ||
            items[to + 682].Data != 0x121212121L || items[to + 684].First != 7 ||
            items[to + 684].Last != 11 || items[to + 1366].Last != x + 3)
            return -108;
        return (int)(items[to].First + items[to + 1365].Data);
    }

    public static int Lifetime(int x)
    {
        var token = new Node { Code = x };
        var data = new int[3];
        ref int slot = ref data[1];
        slot = x;
        data = null;
        GC.Collect();
        if ((x & 1) != 0)
        {
            slot += 7;
            GC.Collect();
            GC.KeepAlive(token);
        }
        else
        {
            slot += 11;
            GC.Collect();
        }
        token = null;
        GC.Collect();
        return slot;
    }
}
