using System;
using System.Runtime.CompilerServices;

public static class ActiveArgCases
{
    public static int Fetch(int x) => Read(__arglist(x, 3));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(__arglist)
    {
        var cursor = new ArgIterator(__arglist);
        if (cursor.GetRemainingCount() != 2 ||
            Type.GetTypeFromHandle(cursor.GetNextArgType()) != typeof(int)) return 101;
        int left = __refvalue(cursor.GetNextArg(), int);
        if (cursor.GetRemainingCount() != 1) return 102;
        int right = __refvalue(cursor.GetNextArg(), int);
        if (cursor.GetRemainingCount() != 0) return 103;
        cursor.End();
        return unchecked(left + right);
    }

    public static int FoldEmpty(int x) => Fold(x, __arglist());
    public static int FoldOne(int x) => Fold(-3, __arglist(x));
    public static int FoldMany(int x) => Fold(x, __arglist(13, x, -7));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Fold(int seed, __arglist)
    {
        var cursor = new ArgIterator(__arglist);
        cursor.End();
        while (cursor.GetRemainingCount() > 0)
        {
            int value = __refvalue(cursor.GetNextArg(TypedReference.TargetTypeToken(__makeref(seed))), int);
            seed = unchecked(31 * seed + value);
        }
        try { cursor.GetNextArg(); }
        catch (InvalidOperationException) { return seed; }
        return 104;
    }

    public static int Copy(int x) => Mutate(__arglist(x, 19));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Mutate(__arglist)
    {
        var first = new ArgIterator(__arglist);
        ArgIterator second = first;
        int value = __refvalue(first.GetNextArg(), int);
        __refvalue(second.GetNextArg(), int) = unchecked(value * 7);
        if (first.GetRemainingCount() != 1 || second.GetRemainingCount() != 1) return 105;
        int nested = Fold(value, __arglist(__refvalue(first.GetNextArg(), int)));
        var again = new ArgIterator(__arglist);
        return unchecked(nested + __refvalue(again.GetNextArg(), int) - __refvalue(second.GetNextArg(), int));
    }

    public static int IncludeFixed(int x) => FromStart(x, 5, __arglist(9));

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static unsafe int FromStart(int x, int offset, __arglist)
    {
        var cursor = new ArgIterator(__arglist, null);
        if (cursor.GetRemainingCount() != 3) return 106;
        int a = __refvalue(cursor.GetNextArg(), int);
        int b = __refvalue(cursor.GetNextArg(), int);
        int c = __refvalue(cursor.GetNextArg(), int);
        return unchecked(a + b * c);
    }
}
