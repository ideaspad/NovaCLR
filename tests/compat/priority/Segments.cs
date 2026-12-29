using System;
using Segment = System.ArraySegment<int>;

public static class SegmentCases
{
    public static int NestedView(int x)
    {
        int[] array = new int[7];
        var all = new Segment(array);
        var view = all.Slice(1).Slice(2, 3);
        Segment copy = view;
        copy[0] = x;
        array[5] = ~x;
        return unchecked(view[0] + 3 * copy[2] + 7 * view.Offset + 11 * view.Count +
                         (view.Array == array ? 13 : 0));
    }

    public static int Equality(int x)
    {
        int[] array = new int[4];
        Segment all = array;
        var view = new Segment(array, 1, 2);
        var same = all.Slice(1, 2);
        int value = x;
        if (same == view) value ^= 1;
        if (view.Equals(same)) value ^= 2;
        if (same != new Segment(new int[4], 1, 2)) value ^= 4;
        if (same != all.Slice(0, 2)) value ^= 8;
        if (same != all.Slice(1)) value ^= 16;
        if (all == new Segment(array)) value ^= 32;
        return value;
    }

    public static int EmptyAndDefault(int x)
    {
        Segment none = default;
        Segment converted = (int[])null;
        Segment empty = Segment.Empty;
        int value = x + none.Offset + none.Count;
        if (none.Array == null) value ^= 1;
        if (none == converted) value ^= 2;
        if (empty != none) value ^= 4;
        if (empty.Array == Segment.Empty.Array) value ^= 8;
        if (empty.Array != Array.Empty<int>()) value ^= 16;
        if (empty.Array == new Segment(new int[0]).ToArray()) value ^= 32;
        if (empty == empty.Slice(0)) value ^= 64;
        return value;
    }

    public static int Snapshot(int x)
    {
        var source = new Segment(new int[4], 1, 2);
        source[0] = x;
        source[1] = 13;
        int[] copy = source.ToArray();
        source[0] = ~x;
        copy[1] = 19;
        int[] dest = new int[5];
        source.CopyTo(dest);
        source.CopyTo(dest, 3);
        return unchecked(copy[0] + copy[1] * 3 + dest[0] * 5 + dest[1] * 7 + dest[3] * 11 + dest[4] * 13);
    }

    public static int Overlap(int x)
    {
        var source = new Segment(new int[6]);
        for (int i = 0; i < source.Count; ++i) source[i] = i ^ x;
        source.Slice(0, 4).CopyTo(source.Slice(1));
        source.Slice(2, 4).CopyTo(source.Slice(0, 4));
        int value = 0;
        for (int i = 0; i < source.Count; ++i) value = unchecked(31 * value + source[i]);
        return value;
    }

    public static int InvalidConstruction(int x)
    {
        int value = x;
        try { _ = new Segment(null); } catch (ArgumentNullException) { value ^= 1; }
        try { _ = new Segment(null, -1, -1); } catch (ArgumentNullException) { value ^= 2; }
        try { _ = new Segment(new int[1], -1, 0); } catch (ArgumentOutOfRangeException) { value ^= 4; }
        try { _ = new Segment(new int[1], 0, -1); } catch (ArgumentOutOfRangeException) { value ^= 8; }
        try { _ = new Segment(new int[1], int.MaxValue, 2); } catch (ArgumentException) { value ^= 16; }
        return value;
    }

    public static int InvalidView(int x)
    {
        Segment none = default;
        var view = new Segment(new int[4], 1, 2);
        int value = x;
        try { _ = none[0]; } catch (ArgumentOutOfRangeException) { value ^= 1; }
        try { none.Slice(-1); } catch (InvalidOperationException) { value ^= 2; }
        try { none.ToArray(); } catch (InvalidOperationException) { value ^= 4; }
        try { view[-1] = x; } catch (ArgumentOutOfRangeException) { value ^= 8; }
        try { _ = view[2]; } catch (ArgumentOutOfRangeException) { value ^= 16; }
        try { view.Slice(3); } catch (ArgumentOutOfRangeException) { value ^= 32; }
        try { view.Slice(1, int.MaxValue); } catch (ArgumentOutOfRangeException) { value ^= 64; }
        return value;
    }

    public static int InvalidCopy(int x)
    {
        Segment none = default;
        var view = new Segment(new int[2]);
        int value = x;
        try { none.CopyTo((int[])null); } catch (InvalidOperationException) { value ^= 1; }
        try { view.CopyTo(none); } catch (InvalidOperationException) { value ^= 2; }
        try { view.CopyTo(view.Slice(1)); } catch (ArgumentException) { value ^= 4; }
        try { view.CopyTo(null, -1); } catch (ArgumentNullException) { value ^= 8; }
        try { view.CopyTo(new int[3], -1); } catch (ArgumentOutOfRangeException) { value ^= 16; }
        try { view.CopyTo(new int[2], 1); } catch (ArgumentException) { value ^= 32; }
        return value;
    }
}
