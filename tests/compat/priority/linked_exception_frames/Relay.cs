using System;
using System.Runtime.CompilerServices;

namespace Relay;

public static class Node
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int First(int x)
    {
        try { return Origin.Node.First(x); }
        catch (InvalidOperationException) { throw; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Swap(int value)
    {
        int first = value;
        int second = 217;
        try { Origin.Node.Swap(ref first, ref second); }
        catch (InvalidOperationException) { throw; }
        return (int)first;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Narrow(int value)
    {
        int first = value;
        try { return Origin.Node.Narrow((ushort)value, ref first); }
        catch (InvalidOperationException) { throw; }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Nest(int depth)
    {
        if (depth == 0) return First(depth);
        return Nest(depth - 1);
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fresh(int x)
    {
        try { return Origin.Node.First(x); }
        catch (Exception error) { throw error; }
    }
}
