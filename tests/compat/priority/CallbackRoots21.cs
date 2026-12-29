using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.CompilerServices;

internal sealed class RootVisitor21
{
    private readonly int[] state;

    internal RootVisitor21(int value)
    {
        state = new int[2];
        state[0] = value;
    }

    internal int Map(int value)
    {
        GC.Collect(0);
        GC.Collect();
        return unchecked(value + state[0] + ++state[1]);
    }

    internal bool Keep(int value)
    {
        GC.Collect();
        return ((value ^ state[0]) & 1) == 0;
    }

    internal int Compare(int left, int right)
    {
        GC.Collect();
        return (state[0] & 1) == 0 ? left - right : right - left;
    }

    internal int Reject(int left, int right)
    {
        GC.Collect();
        throw new ArgumentException();
    }

    internal int Nested(int value)
    {
        var inner = Array.ConvertAll(new[] { value, state[0] }, new RootVisitor21(3).Map);
        GC.Collect();
        return unchecked(inner[0] * 17 + inner[1] + ++state[1]);
    }
}

internal sealed class RootThrow21
{
    internal static int Released;

    internal int Fail(int value)
    {
        GC.Collect();
        throw new InvalidOperationException();
    }

    ~RootThrow21() => Released++;
}

public static class CallbackRoots21Cases
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int[] Data(int x)
    {
        int n = x & 31;
        return new[] { n, n + 1, n + 2, n + 3, n + 4 };
    }

    public static int Convert(int x)
    {
        var result = Array.ConvertAll(Data(x), new RootVisitor21(x).Map);
        GC.Collect();
        return unchecked(result[0] * 31 + result[2] * 3 + result[4]);
    }

    public static int Nested(int x)
    {
        var result = Array.ConvertAll(Data(x), new RootVisitor21(x).Nested);
        return unchecked(result[0] + result[3] * 13 + result[4]);
    }

    public static int FindAll(int x)
    {
        var result = Array.FindAll(Data(x), new RootVisitor21(x).Keep);
        GC.Collect(1);
        return result.Length == 3 ? result[0] * 23 + result[1] * 17 + result[2] : 61;
    }

    public static int ListPredicate(int x)
    {
        var result = new List<int>(Data(x)).FindAll(new RootVisitor21(x).Keep);
        return result.Count == 3 ? result[0] * 53 + result[2] : 67;
    }

    public static int Comparison(int x)
    {
        var data = Data(x);
        Array.Sort(data, new RootVisitor21(x).Compare);
        var list = new List<int>(data);
        list.Sort(new RootVisitor21(~x).Compare);
        GC.Collect();
        return unchecked(data[0] * 37 + list[0] * 23 + list[4]);
    }

    public static int ComparisonFailure(int x)
    {
        try { Array.Sort(Data(x), new RootVisitor21(x).Reject); }
        catch (InvalidOperationException error)
        {
            GC.Collect();
            return error.InnerException is ArgumentException ? x ^ 89 : 83;
        }
        return 97;
    }

    public static int Pipeline(int x)
    {
        return Enumerable.Sum(Enumerable.Select(
            Enumerable.Where(Data(x), new RootVisitor21(x).Keep), new RootVisitor21(7).Map));
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Func<int, int> Build(int x)
    {
        Func<int, int> first = new RootVisitor21(11).Map;
        Func<int, int> last = new RootVisitor21(x).Map;
        return first + last;
    }

    public static int Multicast(int x)
    {
        // During the first listener only the invocation list owns the
        // second listener. Neither target is stored in the caller.
        return Build(x)(x);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static void Fail(int x)
    {
        try { _ = Array.ConvertAll(Data(x), new RootThrow21().Fail); }
        catch (InvalidOperationException) { return; }
        throw new Exception();
    }

    public static int Unwind(int x)
    {
        GC.Collect();
        GC.WaitForPendingFinalizers();
        RootThrow21.Released = 0;
        Fail(x);
        GC.Collect();
        GC.WaitForPendingFinalizers();
        return RootThrow21.Released == 1 ? x ^ 73 : 79;
    }
}
