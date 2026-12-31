using System;
using System.Runtime.CompilerServices;
namespace Kernel.Typed;

public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int Pair(__arglist)
    {
        var first = new ArgIterator(__arglist);
        return __refvalue(first.GetNextArg(), int) * 3 + __refvalue(first.GetNextArg(), int);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    static int TooShort(int input) => Pair(__arglist(input));

    public static int Complete(int x) => Pair(__arglist(x, 2, 3)) + Pair(__arglist(x, 3));
    public static int Weakened(int x) => Pair(__arglist(x, 2)) + TooShort(x);

    public static int Main()
    {
        if (Complete(7) != 47) return 1;
        try
        {
            Weakened(7);
            return 2;
        }
        catch (InvalidOperationException) { return 0; }
    }
}
