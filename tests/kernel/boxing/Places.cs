using System;

namespace Independent;

public static class Places
{
    private static class Cell<T>
    {
        public static int Number;
        public static object Root;
        public static int Visits;

        static Cell()
        {
            ++Visits;
            Number = 17;
            Reenter(ref Number);
        }

        private static void Reenter(ref int alias)
        {
            alias += Number;
        }
    }

    private static int Change(ref int a, ref int b, int x)
    {
        a = x;
        GC.Collect();
        b += 7;
        return a;
    }

    public static int Same(int x)
    {
        int first = Change(ref Cell<int>.Number, ref Cell<int>.Number, x);
        return unchecked(first * 3 + Cell<int>.Number);
    }

    public static int Separate(int x)
    {
        int first = Change(ref Cell<int>.Number, ref Cell<long>.Number, x);
        return unchecked(first * 3 + Cell<long>.Number + Cell<int>.Visits + Cell<long>.Visits);
    }

    private static int Retain(ref object target, int x)
    {
        target = x;
        GC.Collect();
        return (int)target;
    }

    public static int Rooted(int x)
    {
        int first = Retain(ref Cell<int>.Root, x);
        int second = (int)Cell<int>.Root;
        Cell<int>.Root = null;
        return unchecked(first * 3 + second);
    }

    public static int Sweep(int x)
    {
        GC.Collect();
        return x;
    }

    private struct Pair { public object Data; }
    private static Pair pair;
    private static void Attach(ref Pair target, int x) => target.Data = x;

    public static int Composite(int x)
    {
        Attach(ref pair, x);
        GC.Collect();
        int result = (int)pair.Data;
        pair.Data = null;
        return result;
    }

    private static Failed escaped;
    private static int writes;

    private sealed class Failed
    {
        public int Value;
        public Failed(int value)
        {
            Value = value;
            escaped = this;
            ++writes;
            throw null;
        }
    }

    public static int Constructor(int x)
    {
        writes = 0;
        Failed result = null;
        try { result = new Failed(x); }
        catch (NullReferenceException)
        {
            GC.Collect();
            int observed = result == null && writes == 1 ? escaped.Value : -731;
            escaped = null;
            return observed;
        }
        return -732;
    }

    private static void Set(ref object place, object item) => place = item;

    public static int Covariant(int x)
    {
        object[] values = new string[1];
        object saved = "before";
        values[0] = saved;
        int flags = 0;
        try { values[0] = x; }
        catch (ArrayTypeMismatchException) { flags += 1; }
        try { values[1] = x; }
        catch (IndexOutOfRangeException) { flags += 2; }
        try { Set(ref values[0], null); }
        catch (ArrayTypeMismatchException) { flags += 4; }
        GC.Collect();
        return values[0] == saved ? flags : -733;
    }
}

public static class Limits
{
    private static readonly int frozen = 53;
    [ThreadStatic] private static int thread;
    private static int slot;
    private static int Read(in int value) => value;
    private static void Set(ref int value, int x) => value = x;
    private static ref int Return() => ref slot;

    public static int Readonly(int x) => x + Read(in frozen);

    public static int PerThread(int x)
    {
        Set(ref thread, x);
        return thread;
    }

    public static int Escape(int x)
    {
        Return() = x;
        return slot;
    }

}
