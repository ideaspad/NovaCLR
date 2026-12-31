using System;
using System.Runtime.CompilerServices;

namespace Kernel.Typed;

public static class Entry
{
    private sealed class Box
    {
        public int Value;
    }

    public static int Argument(int x)
    {
        TypedReference slot = __makeref(x);
        __refvalue(slot, int) = __refvalue(slot, int) + 3;
        return x;
    }

    public static int Local(int x)
    {
        int value = x + 2;
        TypedReference slot = __makeref(value);
        value ^= 7;
        __refvalue(slot, int) = __refvalue(slot, int) - 1;
        return value;
    }

    public static int Array(int x)
    {
        var values = new int[2];
        values[0] = x;
        values[1] = x + 1;
        TypedReference slot = __makeref(values[1]);
        GC.Collect();
        __refvalue(slot, int) = 3 * __refvalue(slot, int);
        return values[1] - values[0];
    }

    public static int Field(int x)
    {
        var box = new Box { Value = x };
        TypedReference slot = __makeref(box.Value);
        GC.Collect();
        __refvalue(slot, int) = 5 - __refvalue(slot, int);
        return box.Value;
    }

    public static int TypeCheck(int x)
    {
        TypedReference slot = __makeref(x);
        return __reftype(slot) == typeof(int) ? x + 4 : x - 4;
    }

    public static int Mismatch(int x)
    {
        TypedReference slot = __makeref(x);
        try { return __refvalue(slot, short); }
        catch (InvalidCastException) { return x + 17; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Update(TypedReference slot)
    {
        int before = __refvalue(slot, int);
        __refvalue(slot, int) = before + 9;
        return before;
    }

    public static int Pass(int x)
    {
        int before = Update(__makeref(x));
        return 3 * x + before;
    }

    // Separate acceptance of the call site from iterator consumption.
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Ignore(int seed, __arglist) => seed + 13;

    public static int Varargs(int x) => Ignore(x, __arglist(2, x));
    public static int Empty(int x) => Ignore(x, __arglist());

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Read(int seed, __arglist)
    {
        var cursor = new ArgIterator(__arglist);
        int count = cursor.GetRemainingCount();
        while (cursor.GetRemainingCount() > 0)
        {
            if (Type.GetTypeFromHandle(cursor.GetNextArgType()) != typeof(int)) return -901;
            seed = 3 * seed + __refvalue(cursor.GetNextArg(), int);
        }
        cursor.End();
        return seed + count;
    }

    public static int Iterator(int x) => Read(x, __arglist(7, x));
    public static int EmptyIterator(int x) => Read(x, __arglist());

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int UseCopy(__arglist)
    {
        var left = new ArgIterator(__arglist);
        var right = left;
        TypedReference first = left.GetNextArg();
        __refvalue(first, int) = __refvalue(first, int) + 31;
        if (right.GetRemainingCount() != 2 || left.GetRemainingCount() != 1) return -902;
        int observed = __refvalue(right.GetNextArg(), int);
        int tail = __refvalue(left.GetNextArg(), int);
        left.End();
        right.End();
        return observed - tail;
    }

    public static int CursorCopy(int x) => UseCopy(__arglist(x, 3));

    // Negative controls. The comparison process observes the exceptions.
    public static int WrongType(int x) => __refvalue(__makeref(x), short);

    public static int DefaultIterator(int x)
    {
        ArgIterator value = default;
        return x + value.GetRemainingCount();
    }

    public static int EmptyHandle(int x)
    {
        var value = new ArgIterator(default(RuntimeArgumentHandle));
        value.End();
        return x;
    }
}
