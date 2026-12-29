using System;
using System.Collections.Generic;
using Other;

public static class Entry
{
    public static int Echo(int x)
    {
        var a = new List<int> { x };
        var b = Operations.Echo(a);
        GC.Collect();
        b.Add(13);
        return a == b && Operations.Echo(null) == null ? a[1] + b.Count : -21;
    }

    public static int Append(int x)
    {
        var a = new List<int> { 11 };
        var b = Operations.Append(a, x);
        GC.Collect();
        return a == b ? b[0] + a.Count + a[1] : -22;
    }

    public static int Factory(int x)
    {
        var a = Operations.Make(x);
        GC.Collect();
        return a[1] + Operations.Observe(a);
    }

    public static int Observe(int x) => Operations.Observe(new List<int> { x, 9 });

    public static int Catch(int x)
    {
        var a = new List<int> { 5 };
        try { Operations.Fail(a, x); }
        catch (InvalidOperationException) { GC.Collect(); return a[1] + a.Count; }
        return -23;
    }

    public static int Null(int x)
    {
        try { return Operations.Observe(null); }
        catch (NullReferenceException) { return x + 77; }
    }

    public static int Closed(int x)
    {
        var a = new List<int> { 17 };
        var b = Operations.Append<int>(a, x);
        GC.Collect();
        return a == b ? Operations.Last(b) + a.Count : -24;
    }

    public static int Both(int x)
    {
        var a = new List<int>();
        Operations.Append(a, 23);
        Operations.Append<int>(a, x);
        return Operations.Last(a) + a[0];
    }

    public static int ClosedCatch(int x)
    {
        var a = new List<int>();
        try { Operations.Fail<int>(a, x); }
        catch (InvalidOperationException) { GC.Collect(); return Operations.Last(a); }
        return -25;
    }

    public static int Owner(int x)
    {
        var a = new List<int> { 17 };
        var b = Bucket<int>.Append(a, x);
        GC.Collect();
        return a == b ? Bucket<int>.Last(b) + a.Count : -26;
    }

    public static int Shared(int x)
    {
        var a = new List<int>();
        var b = Relay<int>.Keep(a);
        var c = Bucket<int>.Pair<int>(a, b, x);
        GC.Collect();
        return c == b && a == c ? Bucket<int>.Last(c) + a.Count : -27;
    }

    public static int Distinct(int x)
    {
        var a = new List<int>();
        var b = new List<int>();
        try { Bucket<int>.Pair<int>(a, b, x); }
        catch (InvalidOperationException) { GC.Collect(); return a.Count + Bucket<int>.Last(b); }
        return -28;
    }

    public static int Receiver(int x)
    {
        var a = new Pocket<int>();
        var b = new Pocket<int>();
        a.Set(new List<int> { 13 });
        GC.Collect();
        var shared = b.Set(a.Read());
        var old = a.Push(x);
        a.Set(null);
        GC.Collect();
        return b.Read() == old && old == shared && a.Read() == null ? shared[1] + b.Read().Count : -29;
    }

    public static int Reenter(int x)
    {
        var holder = new Pocket<int>();
        var old = holder.Set(new List<int> { 7 });
        var next = new List<int> { 19 };
        var result = holder.Replace(next, x);
        GC.Collect();
        old.Add(31);
        return next == result && old != result ? holder.Read()[1] + old[1] : -30;
    }

    public static int HolderCatch(int x)
    {
        var holder = new Pocket<int>();
        holder.Set(new List<int>());
        try { holder.Fail(x); }
        catch (InvalidOperationException) { GC.Collect(); return holder.Read()[0]; }
        return -31;
    }

    public static int ConcreteHolder(int x)
    {
        var a = new Concrete();
        var b = new Concrete();
        a.Set(new List<int> { x });
        GC.Collect();
        var original = b.Set(a.Read());
        a.Set(null);
        GC.Collect();
        b.Read().Add(37);
        return a.Read() == null && original == b.Read() ? original[0] + original[1] : -32;
    }

    public static int Walk(int x)
    {
        var holder = new Walker();
        holder.Store(new List<int> { 11, x, 13 });
        return holder.Sum();
    }

    public static int EmptyWalk(int x)
    {
        var holder = new Walker();
        holder.Store(new List<int>());
        return holder.Sum() + x;
    }

    public static int CursorCopy(int x)
    {
        var holder = new Walker();
        holder.Store(new List<int> { x, 7, 19 });
        return holder.Copy();
    }

    public static int Change(int x)
    {
        var holder = new Walker();
        var shared = new List<int> { 31 };
        holder.Store(shared);
        try { holder.Mutate(x); }
        catch (InvalidOperationException) { GC.Collect(); return shared[1] + holder.Read().Count; }
        return -35;
    }

    public static int GenericWalk(int x)
    {
        var holder = new GenericWalker<int>();
        holder.Store(new List<int> { 5, x });
        int last = holder.LastOr(7);
        holder.Store(new List<int>());
        return last + holder.LastOr(29);
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8) throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { Echo, Append, Factory, Observe, Catch, Null, Closed, Both, ClosedCatch,
                                                       Owner, Shared, Distinct, Receiver, Reenter,
                                                       HolderCatch, ConcreteHolder, Walk, EmptyWalk,
                                                       CursorCopy, Change, GenericWalk })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(input, run)));
    }
}
