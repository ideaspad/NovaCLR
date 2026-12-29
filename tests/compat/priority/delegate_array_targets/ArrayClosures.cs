using System;
using System.Runtime.CompilerServices;

public static class ArrayClosures
{
    private delegate int Direct(int[] state, int value);
    private delegate int Objects(object[] state, int value);
    private delegate int Bound(int value);

    private static int Read(object state, int value) => ((int[])state)[0] ^ value;
    private static int ReadArray(int[] state, int value) => state == null ? value ^ 27 : state[0] ^ value;
    private static int ReadObjects(object[] state, int value) => ((int[])state[0])[0] ^ value;

    public static int General(int x)
    {
        int[] state = new int[1];
        var source = new Func<object, int, int>(Read);
        var call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, source.Method);
        state[0] = 27;
        return ReferenceEquals(call.Target, state) ? call(x) : -1;
    }

    public static int Exact(int x)
    {
        int[] state = new int[1];
        state[0] = 27;
        var source = new Direct(ReadArray);
        var call = (Bound)Delegate.CreateDelegate(typeof(Bound), state, source.Method);
        var copy = (Bound)call.Clone();
        return call == copy && ReferenceEquals(copy.Target, state) ? copy(x) : -2;
    }

    public static int Empty(int x)
    {
        var source = new Direct(ReadArray);
        var call = (Bound)Delegate.CreateDelegate(typeof(Bound), null, source.Method);
        return call.Target == null ? call(x) : -3;
    }

    public static int Wrong(int x)
    {
        var source = new Direct(ReadArray);
        if (Delegate.CreateDelegate(typeof(Bound), new object[1], source.Method, false) != null) return -4;
        try { Delegate.CreateDelegate(typeof(Bound), new object[1], source.Method, true); }
        catch (ArgumentException) { return x ^ 27; }
        return -5;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> Capture()
    {
        int[] item = new int[1];
        item[0] = 27;
        object[] state = new object[1];
        state[0] = item;
        var source = new Objects(ReadObjects);
        var call = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, source.Method);
        return ReferenceEquals(call.Target, state) ? call : null;
    }

    public static int Nested(int x)
    {
        var call = Capture();
        GC.Collect();
        return call != null ? call(x) : -6;
    }

    public static int Callback(int x)
    {
        int[] state = new int[1];
        state[0] = 27;
        var source = new Direct(ReadArray);
        var call = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), state, source.Method);
        int[] input = new int[1];
        input[0] = x;
        return Array.ConvertAll(input, call)[0];
    }

    private static Func<int, int> saved;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static WeakReference<int[]> Bind(int mask)
    {
        int[] state = new int[1];
        state[0] = mask;
        var method = saved == null ? new Direct(ReadArray).Method : saved.Method;
        saved = (Func<int, int>)Delegate.CreateDelegate(typeof(Func<int, int>), state, method);
        return new WeakReference<int[]>(state);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static bool Matches(WeakReference<int[]> watch, int mask) =>
        watch.TryGetTarget(out int[] state) && ReferenceEquals(state, saved.Target) && saved(0) == mask;

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Consume(int x)
    {
        int result = saved(x);
        saved = null;
        return result;
    }

    public static int Replace(int x)
    {
        var old = Bind(43);
        GC.Collect();
        if (!Matches(old, 43)) return -7;
        var current = Bind(27);
        GC.Collect();
        if (old.TryGetTarget(out _) || !Matches(current, 27)) return -8;
        int result = Consume(x);
        GC.Collect();
        return current.TryGetTarget(out _) ? -9 : result;
    }

    private static void Row(string name, Func<int, int> invoke)
    {
        Console.Write("ArrayClosures\t" + name);
        foreach (int x in new int[] { 0, 1, -1, int.MinValue, int.MaxValue })
            Console.Write("\t" + invoke(x));
        Console.WriteLine();
    }

    public static void Main()
    {
        Row(nameof(General), General);
        Row(nameof(Exact), Exact);
        Row(nameof(Empty), Empty);
        Row(nameof(Wrong), Wrong);
        Row(nameof(Nested), Nested);
        Row(nameof(Callback), Callback);
        Row(nameof(Replace), Replace);
    }
}
