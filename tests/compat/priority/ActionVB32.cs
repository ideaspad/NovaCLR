using F = Microsoft.VisualBasic.CompilerServices.ObjectFlowControl.ForLoopControl;
using Microsoft.VisualBasic.CompilerServices;
#nullable disable
using System;
using C = Microsoft.VisualBasic.Collection;

public static class ActionVB32Cases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int n = 17;
        for (int i = 0; i < value.Length; i++) n = unchecked(n * 31 + value[i]);
        return n;
    }

    public static int Keys(int x)
    {
        var c = new C();
        c.Add(31, "a");
        c.Add(47, "b");
        c.Add(x, "1");
        return (int)c[1] + (int)c["1"] + 7 * (int)c[(object)"B"] + 13 * c.Count + (c.Contains("A") ? 5 : 0);
    }

    public static int Normalize(int x)
    {
        var c = new C();
        c.Add(x, "é");
        c.Add("word", "");
        return (c.Contains("E\u0301") ? 1 : 0) + (int)c["É"] + Hash((string)c[""]);
    }

    public static int Duplicate(int x)
    {
        var c = new C();
        c.Add(31, "a");
        try { c.Add(x, "A"); }
        catch (ArgumentException) { return c.Count + (int)c[1]; }
        return -1;
    }

    public static int Clear(int x)
    {
        var c = new C();
        c.Add(7, "a");
        c.Add("word", "b");
        c.Clear();
        c.Add(x, "A");
        return c.Count + (int)c[1] + (c.Contains("b") ? 1 : 0);
    }

    public static int Position(int x)
    {
        var c = new C();
        c.Add(1, "a");
        c.Add(4, "z");
        c.Add(3, "b", "Z");
        c.Add(2, null, null, "A");
        c.Add(5, null, c.Count + 1);
        c.Add(0, null, null, 0);
        return (int)c[1 + (x & 3)] + (int)c[6] * 31 + (int)c[3] * 11;
    }

    public static int Remove(int x)
    {
        var c = new C();
        c.Add(11, "A");
        c.Add(22, "B");
        c.Add(33, "C");
        c.Remove("b");
        c.Remove(1 + (x & 1));
        return (int)c[1] + 37 * c.Count + (c.Contains("b") ? 19 : 0);
    }

    public static int Identity(int x)
    {
        var c = new C();
        object v = x;
        c.Add(v, "box");
        c.Add(null, "nil");
        GC.Collect();
        return (v == c["Box"] ? 1 : 0) + (c[2] == null ? 2 : 0) + (v == c[(object)1] ? 4 : 0) + (int)c[1];
    }

    public static int Floating(int x)
    {
        var c = new C();
        c.Add(17);
        c.Add(43);
        c.Add(61);
        return (int)c[(object)(x < 0 ? 1.5 : 2.5)] + (int)c[(object)3L];
    }

    public static int EnumIdentity(int x)
    {
        var c = new C();
        object boxed = x;
        c.Add(boxed);
        var a = c.GetEnumerator();
        var b = c.GetEnumerator();
        int n = (a == b ? 1 : 0) + (a.Current == null ? 2 : 0);
        a.MoveNext();
        c.Remove(1);
        GC.Collect();
        return n + (a.Current == boxed ? 4 : 0) + (b.MoveNext() ? 8 : 0) + (int)a.Current;
    }

    public static int LiveInsert(int x)
    {
        var c = new C();
        c.Add(1);
        c.Add(2);
        c.Add(3);
        var it = c.GetEnumerator();
        it.MoveNext();
        c.Add(9, null, 1 + (x & 3));
        int n = (int)it.Current;
        while (it.MoveNext()) n = 10 * n + (int)it.Current;
        return n;
    }

    public static int LiveRemove(int x)
    {
        var c = new C();
        c.Add(1);
        c.Add(2);
        c.Add(3);
        var it = c.GetEnumerator();
        it.MoveNext();
        c.Remove(x < 0 ? 1 : x > 0 ? 2 : 3);
        int n = (int)it.Current;
        while (it.MoveNext()) n = 10 * n + (int)it.Current;
        return n;
    }

    public static int EnumeratorReset(int x)
    {
        var c = new C();
        var it = c.GetEnumerator();
        c.Add(3);
        it.MoveNext();
        c.Clear();
        c.Add(5);
        int n = (int)it.Current + (it.MoveNext() ? 7 : 0);
        c.Add(9);
        n += (it.MoveNext() ? 31 : 0) + (it.Current == null ? 11 : 0);
        it.Reset();
        while (it.MoveNext()) n = n * 10 + (int)it.Current;
        return n + x;
    }

    public static int EnumerationRoots(int x)
    {
        var c = new C();
        c.Add(x);
        c.Add(3);
        var it = c.GetEnumerator();
        c = null;
        GC.Collect();
        int n = 0;
        while (it.MoveNext()) n = 10 * n + (int)it.Current;
        return n;
    }

    public static int InvalidKeys(int x)
    {
        var c = new C();
        int n = 0;
        try { c.Remove("absent"); } catch (ArgumentException e) { n += Hash(e.ParamName); }
        try { c.Remove(null); } catch (ArgumentNullException e) { n += Hash(e.ParamName); }
        try { c.Contains(null); } catch (ArgumentException e) { n += 3 * Hash(e.ParamName); }
        try { _ = c["bad"]; } catch (ArgumentException e) { n += 11 * Hash(e.ParamName); }
        return n + x;
    }

    public static int InvalidPosition(int x)
    {
        var c = new C();
        c.Add(17);
        int n = 0;
        try { c.Add(2, "b", 0); } catch (ArgumentOutOfRangeException e) { n += Hash(e.ParamName); }
        try { c.Add(3, null, "missing"); } catch (ArgumentException e) { n += Hash(e.ParamName); }
        try { c.Add(4, null, null, "missing"); } catch (ArgumentException e) { n += Hash(e.ParamName); }
        try { c.Add(5, null, 1, 1); } catch (ArgumentException) { n += 7; }
        try { _ = c[x]; } catch (IndexOutOfRangeException) { n += 11; }
        return n + c.Count;
    }

    public static int ObjectPosition(int x)
    {
        var c = new C();
        c.Add(91, "a");
        int n = (int)c[(object)'a'];
        try { _ = c[new object()]; } catch (ArgumentException e) { n += Hash(e.ParamName); }
        try { _ = c[(object)long.MaxValue]; } catch (ArgumentException e) { n += Hash(e.ParamName); }
        return n + x;
    }

public static int Loop(int x)
    {
        object loop = null, value = null;
        bool run = F.ForLoopInitObj(null, x < 0 ? 6 : 0, x < 0 ? 1 : 5, x < 0 ? -2 : 2, ref loop, ref value);
        int n = 0;
        while (run)
        {
            n = n * 11 + (int)value;
            run = F.ForNextCheckObj(value, loop, ref value);
        }
        return n + 7 * (int)value;
    }

    public static int NoIterations(int x)
    {
        object loop = null, value = null;
        bool run = F.ForLoopInitObj(1, 6, 4, x < 0 ? 0 : 1, ref loop, ref value);
        int n = (int)value + (run ? 11 : 0);
        bool next = F.ForNextCheckObj(7, loop, ref value);
        return n * 31 + (int)value + (next ? 3 : 0);
    }

    public static int LoopLong(int x)
    {
        object loop = null, value = null;
        bool run = F.ForLoopInitObj(null, 4L, x < 0 ? 1 : 8, x < 0 ? -1 : 2, ref loop, ref value);
        int n = 0;
        while (run)
        {
            n = n * 10 + (int)(long)value;
            run = F.ForNextCheckObj(value, loop, ref value);
        }
        return n;
    }

    public static int LoopDouble(int x)
    {
        object loop = null, value = null;
        bool run = F.ForLoopInitObj(null, 1.25, x < 0 ? -2.0 : 3.5, x < 0 ? -1.25 : 0.5, ref loop, ref value);
        int n = 0;
        while (run)
        {
            n = n * 17 + (int)(4 * (double)value);
            run = F.ForNextCheckObj(value, loop, ref value);
        }
        return n;
    }

    public static int LoopString(int x)
    {
        object loop = null, value = null;
        bool run = F.ForLoopInitObj(null, "2", "4", x < 0 ? "0.5" : "1", ref loop, ref value);
        int n = 0;
        while (run)
        {
            n = 10 * n + (int)(2 * (double)value);
            run = F.ForNextCheckObj(value, loop, ref value);
        }
        return n;
    }

    public static int CopyIntArray(int x)
    {
        var source = new int[3];
        source[0] = x;
        source[1] = 7;
        source[2] = 9;
        var destination = new int[x < 0 ? 2 : 4];
        destination[destination.Length - 1] = 31;
        var returned = Utils.CopyArray(source, destination);
        return (returned == destination ? 1 : 0) + destination[0] + 17 * destination[destination.Length - 1];
    }

    public static int CopyEmpty(int x)
    {
        int[] destination = new int[2];
        destination[0] = x;
        return (Utils.CopyArray(null, destination) == destination ? 1 : 0)
            + (Utils.CopyArray(new int[0], destination) == destination ? 2 : 0) + destination[0];
    }

public static int LoopFailures(int x)
    {
        object state = null, value = null;
        int n = 0;
        try { _ = F.ForLoopInitObj(null, "1", 3, 1, ref state, ref value); }
        catch (ArgumentException) { n = 1; }
        try { _ = F.ForLoopInitObj(null, 1, null, 1, ref state, ref value); }
        catch (ArgumentException) { n += 2; }
        try { _ = F.ForNextCheckObj(1, new object(), ref value); }
        catch (InvalidCastException) { n += 4; }
        return n + x;
    }

    public static int LoopParallel(int x)
    {
        object a = null, b = null, u = null, v = null;
        F.ForLoopInitObj(null, 1, 3, 1, ref a, ref u);
        F.ForLoopInitObj(null, 4, 2, -1, ref b, ref v);
        GC.Collect();
        int n = (a == b ? 1 : 0);
        if (F.ForNextCheckObj(u, a, ref u)) n += 13 * (int)u;
        if (F.ForNextCheckObj(v, b, ref v)) n += 7 * (int)v;
        return n + x;
    }

    public static int CopyNullDestination(int x)
    {
        try { _ = Utils.CopyArray(new int[x & 1], null); }
        catch (NullReferenceException) { return 7; }
        return 3;
    }

public static int LoopOverflow(int x)
    {
        int start = x < 0 ? int.MinValue : int.MaxValue;
        object state = null, current = null;
        bool ok = F.ForLoopInitObj(null, start, start, x < 0 ? -1 : 1, ref state, ref current);
        int n = ok ? 1 : 0;
        if (F.ForNextCheckObj(current, state, ref current)) n += 2;
        long result = (long)current;
        return n + (result < int.MinValue ? 4 : 0) + (result > int.MaxValue ? 8 : 0);
    }

    public static int LoopSingle(int x)
    {
        object state = null, current = null;
        bool ok = F.ForLoopInitObj(null, 4, x < 0 ? 1 : 6, x < 0 ? -1.25f : 0.75f, ref state, ref current);
        int n = 0;
        while (ok)
        {
            n = 31 * n + (int)((float)current * 4);
            ok = F.ForNextCheckObj(current, state, ref current);
        }
        return n;
    }
}
