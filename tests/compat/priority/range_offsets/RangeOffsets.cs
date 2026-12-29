using System;

public sealed class Window
{
    public int Reads;
    public int Visits;

    public int Length
    {
        get { Reads++; return 13; }
    }

    public int this[int position]
    {
        get { Visits++; return position * 7; }
    }

    public int Slice(int start, int count)
    {
        Visits++;
        return start * 101 + count;
    }
}

public static class RangeOffsets
{
    public static int Indexed(int x)
    {
        var window = new Window();
        var index = new Index(x & 7, (x & 1) != 0);
        int value = window[index];
        return value + 1000 * window.Reads + 10000 * window.Visits;
    }

    public static int Sliced(int x)
    {
        var window = new Window();
        Range range = (x & 3)..^(x & 7);
        int value = window[range];
        return value + 1000 * window.Reads + 10000 * window.Visits;
    }

    public static int Coordinates(int x)
    {
        Range range = ^(8 + (x & 3))..^(x & 7);
        var (offset, length) = range.GetOffsetAndLength(12);
        return offset * 31 + length;
    }

    public static int Edges(int x)
    {
        var index = ^int.MaxValue;
        var front = new Index(x & int.MaxValue, false);
        return unchecked(index.GetOffset(x) ^ front.GetOffset(x));
    }

    public static int Fault(int x)
    {
        Range range = 5..2;
        try { return range.GetOffsetAndLength(7).Length; }
        catch (ArgumentOutOfRangeException ex) { return ex.ParamName == "length" ? x ^ 31 : 19; }
    }

    public static int Negative(int x)
    {
        Range range = Range.All;
        var pair = range.GetOffsetAndLength(x);
        return pair.Offset ^ pair.Length;
    }

    public static int Inspect(int x)
    {
        var index = new Index(x & int.MaxValue, (x & 1) != 0);
        return index.IsFromEnd ? ~index.Value : index.Value;
    }

    public static int Recovery(int x)
    {
        Range range = ^1..^0;
        int count = 0;
        try { count = range.GetOffsetAndLength(0).Length; }
        catch (ArgumentOutOfRangeException) { count = 100; }
        var (offset, length) = range.GetOffsetAndLength(1 + (x & 7));
        return count + offset * 13 + length;
    }

    public static int Element(int x)
    {
        Range[] data = new Range[2];
        data[1] = (x & 3)..^1;
        ReadOnlySpan<Range> ranges = data;
        GC.Collect();
        var pair = ranges[1].GetOffsetAndLength(7);
        return pair.Length + ranges[1].Start.GetOffset(7) * 17;
    }

    public static int Boundary(int x)
    {
        int n = x & 7;
        Range pastEnd = 0..(n + 1);
        try { return pastEnd.GetOffsetAndLength(n).Length; }
        catch (ArgumentOutOfRangeException ex)
        {
            Range empty = n..^0;
            var pair = empty.GetOffsetAndLength(n);
            return ex.ParamName == "length" ? pair.Offset * 97 + pair.Length : -1;
        }
    }

    public static void Main()
    {
        foreach (var name in new[] { nameof(Indexed), nameof(Sliced), nameof(Coordinates), nameof(Edges),
                                     nameof(Fault), nameof(Negative), nameof(Inspect), nameof(Recovery),
                                     nameof(Element), nameof(Boundary) })
        {
            var method = typeof(RangeOffsets).GetMethod(name)!.CreateDelegate<Func<int, int>>();
            Console.Write("RangeOffsets\t" + name);
            foreach (int x in new[] { 0, 1, -1, int.MinValue, int.MaxValue })
                Console.Write("\t" + method(x));
            Console.WriteLine();
        }
    }
}
