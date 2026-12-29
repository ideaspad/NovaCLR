using System;
using System.Runtime.CompilerServices;

namespace Origin;

public static class Node
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int First(int x) => throw new InvalidOperationException("leaf");

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Swap<T>(ref T left, ref T right) where T : struct
    {
        T item = left;
        left = right;
        right = item;
        throw new InvalidOperationException("swap");
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Narrow(ushort x, ref int value)
    {
        value = x;
        throw new InvalidOperationException("narrow");
    }
}
