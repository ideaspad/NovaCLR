using System;
using System.Diagnostics;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

namespace West
{
    public class Base : Exception
    {
        public int Value;
    }
    public sealed class Leaf : Base
    {
        public int Detail;
    }
}

public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bare(int value) => throw new West.Leaf();

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int value) => throw new West.Leaf { Value = value, Detail = value + 31 };

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Inside(int value)
    {
        try { throw new West.Leaf { Value = value, Detail = 41 }; }
        catch (West.Leaf e) when (e.Value == value)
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
    public static int Forward(Func<int, int> callback, int value)
    {
        try { return callback(value); }
        catch (West.Base own) when (own.Value == value) { return own.Value ^ 0x5500; }
        catch (East.Leaf other) when (other.Detail >= value)
        {
            other.Value += 3;
            Edi.Capture(other).Throw();
            return -24;
        }
        catch (East.Base) { throw; }
    }
}
