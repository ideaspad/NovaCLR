using System;
using System.Collections.Generic;

public static class Collections31Cases
{
    private static int Observe(SortedSet<int> set, int mode, int x)
    {
        var it = set.GetEnumerator();
        if (mode == 0) set.UnionWith(new[] { x, x });
        if (mode == 1) set.ExceptWith(new[] { 2, 3, -2 });
        if (mode == 2) set.IntersectWith(new[] { x, x });
        if (mode == 3) set.IntersectWith(Array.Empty<int>());
        if (mode == 4) set.UnionWith(Array.Empty<int>());
        if (mode == 5) set.SymmetricExceptWith(Array.Empty<int>());
        if (mode == 6) set.ExceptWith(new[] { 2 });
        if (mode == 7) set.IntersectWith(new[] { x, -10, 10 });
        if (mode == 8) set.UnionWith(set);
        if (mode == 9) set.ExceptWith(set);
        if (mode == 10) set.IntersectWith(set);
        if (mode == 11) set.IntersectWith(new SortedSet<int>(set));
        if (mode == 12) set.UnionWith(new SortedSet<int>(set));
        if (mode == 13) set.UnionWith(new SortedSet<int> { x });
        if (mode == 14) set.UnionWith(new SortedSet<int>());
        if (mode == 15) set.ExceptWith(new SortedSet<int> { 2 });
        try { return it.MoveNext() ? 1 : 2; }
        catch (InvalidOperationException) { return 4; }
    }

    public static int Singleton(int x)
    {
        int result = 0;
        for (int mode = 0; mode < 8; mode++)
            result = result * 8 + Observe(new SortedSet<int> { x }, mode, x);
        return result;
    }

    public static int Empty(int x)
    {
        int result = 0;
        for (int mode = 0; mode < 8; mode++)
            result = result * 8 + Observe(new SortedSet<int>(), mode, x);
        return result;
    }

    public static int Mixed(int x)
    {
        int result = 0;
        for (int mode = 0; mode < 8; mode++)
            result = result * 8 + Observe(new SortedSet<int> { x, -10, 10 }, mode, x);
        return result;
    }

    public static int SetSources(int x)
    {
        int result = 0;
        for (int mode = 8; mode < 16; mode++)
            result = result * 8 + Observe(new SortedSet<int> { x, -10, 10 }, mode, x);
        return result;
    }

    public static int EmptySources(int x)
    {
        int result = 0;
        for (int mode = 8; mode < 16; mode++)
            result = result * 8 + Observe(new SortedSet<int>(), mode, x);
        return result;
    }

    public static int SingleSources(int x)
    {
        int result = 0;
        for (int mode = 8; mode < 16; mode++)
            result = result * 8 + Observe(new SortedSet<int> { x }, mode, x);
        return result;
    }

    public static int CopyRange(int x)
    {
        var a = new HashSet<int> { x, 5 };
        var b = new SortedSet<int> { x, 5 };
        var dst = new[] { 1, 2, 3, 4 };
        int h = 0;
        try { a.CopyTo(dst, 0, 3); }
        catch (ArgumentException) { h |= 1; }
        try { b.CopyTo(dst, 0, 3); }
        catch (ArgumentException) { h |= 2; }
        try { a.CopyTo(dst, 5, 0); }
        catch (ArgumentOutOfRangeException) { h |= 4; }
        catch (ArgumentException) { h |= 8; }
        try { b.CopyTo(dst, 5, 0); }
        catch (ArgumentOutOfRangeException) { h |= 16; }
        catch (ArgumentException) { h |= 32; }
        return unchecked(h + dst[0] * 7 + dst[1] * 19 + dst[2] * 31);
    }
}
