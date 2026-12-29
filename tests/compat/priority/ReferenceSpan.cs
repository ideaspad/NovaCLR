using System;

public static class ReferenceSpanCases
{
    public static int Strings(int x)
    {
        string[] a = new string[6];
        a[1] = "left";
        a[2] = "old";
        a[4] = "right";
        ReadOnlySpan<string> all = a;
        var view = new ReadOnlySpan<string>(a, 1, 4);
        var tail = view.Slice(1);
        if (view != all.Slice(1, 4) || !(all == new ReadOnlySpan<string>(a))) return -1;
        if (tail[1] != null || all[0] != null || tail[2] != "right") return -2;
        a[2] = x < 0 ? "new" : "replacement";
        return view[1].Length + 3 * tail[0].Length + 5 * all.Length
            + 7 * view.GetPinnableReference().Length + 11 * tail.Length;
    }

    public static int Objects(int x)
    {
        object[] a = new object[5];
        a[1] = new object();
        a[2] = x;
        ReadOnlySpan<object> all = a;
        ReadOnlySpan<object> view = new ReadOnlySpan<object>(a, 1, 3);
        if (view != all.Slice(1, 3) || !(new ReadOnlySpan<object>(a) == all)) return -1;
        object original = view.GetPinnableReference();
        if (original != a[1] || view[2] != null) return -2;
        a[1] = new object();
        if (original == view[0] || view[0] != a[1]) return -3;
        return unchecked((int)view.Slice(1)[0] + 5 * view.Length + 7 * all.Length);
    }

    public static int Empty(int x)
    {
        string[] strings = null;
        object[] objects = null;
        ReadOnlySpan<string> text = strings;
        ReadOnlySpan<object> refs = objects;
        if (text != ReadOnlySpan<string>.Empty || refs != ReadOnlySpan<object>.Empty) return -1;
        if (!text.IsEmpty || !refs.IsEmpty || text.Length != 0 || refs.Length != 0) return -2;
        if (text == new ReadOnlySpan<string>(new string[0])) return -3;
        if (refs == new ReadOnlySpan<object>(new object[0])) return -4;
        if (new ReadOnlySpan<string>(null, 0, 0) != text) return -5;
        if (new ReadOnlySpan<object>(null, 0, 0) != refs) return -6;
        return x ^ 61;
    }

    public static int Bounds(int x)
    {
        ReadOnlySpan<object> refs = new object[3];
        ReadOnlySpan<string> text = new string[4];
        int mask = 0;
        try { _ = refs[-1]; }
        catch (IndexOutOfRangeException) { mask |= 1; }
        try { _ = text[4]; }
        catch (IndexOutOfRangeException) { mask |= 2; }
        try { refs.Slice(3, 1); }
        catch (ArgumentOutOfRangeException) { mask |= 4; }
        try { text.Slice(int.MaxValue); }
        catch (ArgumentOutOfRangeException) { mask |= 8; }
        try { mask += new ReadOnlySpan<string>(null, 0, 1).Length; }
        catch (ArgumentOutOfRangeException) { mask |= 16; }
        try { mask += new ReadOnlySpan<object>(new object[2], -1, 1).Length; }
        catch (ArgumentOutOfRangeException) { mask |= 32; }
        return x ^ mask;
    }
}
