using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

namespace East
{
    public class Base : Exception
    {
        public int Value;
        public Base() { }
        public Base(string message) : base(message) { }
        public Base(string message, Exception cause) : base(message, cause) { }
    }

    public sealed class Leaf : Base
    {
        public int Detail;
        public Leaf() { }
        public Leaf(string message) : base(message) { }
        public Leaf(string message, Exception cause) : base(message, cause) { }
    }
}

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bare(int x) => throw new East.Leaf { Value = x, Detail = 17 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Message(string text) => throw new East.Leaf(text) { Value = 16, Detail = 19 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Wrap(Exception inner) => throw new East.Leaf("east", inner) { Value = 31, Detail = 17 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Parcel(int x) =>
        throw new East.Leaf("outer", new InvalidOperationException("cause")) { Value = x, Detail = 23 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Restore(Edi capture)
    {
        capture.Throw();
        return -101;
    }
}
