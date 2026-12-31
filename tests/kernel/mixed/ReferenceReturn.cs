using System;
using System.Runtime.CompilerServices;

namespace Mixed;

public static class ReferenceReturn
{
    private sealed class Cell
    {
        public int Value;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static Cell Make(int x)
    {
        var cell = new Cell { Value = x };
        GC.Collect();
        return cell;
    }

    public static int RoundTrip(int x)
    {
        Cell result = Make(x);
        GC.Collect();
        return result.Value + 7;
    }

    private static int Add(int x) => x + 7;

    public static int Delegate(int x)
    {
        var callback = new Func<int, int>(Add);
        GC.Collect();
        return callback(x);
    }

    public static unsafe int Indirect(int x)
    {
        delegate* managed<int, int> callback = &Add;
        return callback(x);
    }
}
