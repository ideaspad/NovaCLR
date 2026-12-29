using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

namespace East
{
    public class Base : Exception
    {
        public int Value;
    }
    public sealed class Leaf : Base
    {
        public int Detail;
    }
    internal sealed class Hidden : Base { }
}

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bare(int value) => throw new East.Leaf();

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int value) => throw new East.Leaf { Value = value, Detail = value + 17 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Inside(int value)
    {
        try { throw new East.Leaf { Value = value, Detail = 41 }; }
        catch (East.Leaf e) when (e.Value == value)
        {
            e.Detail += 2;
            Edi.Capture(e).Throw();
            return -19;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Restore(Edi capture)
    {
        capture.Throw();
        return -20;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int PrivateLeaf(int value) => throw new East.Hidden { Value = value ^ 23 };
}
