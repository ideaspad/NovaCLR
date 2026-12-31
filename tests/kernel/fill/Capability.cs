using System;

namespace Unrelated;

public static class Exercises
{
    private sealed class Child
    {
        public int X;
    }

    private struct Pair
    {
        public Child A;
        public Child B;
    }

    public static int NumberFill(int x)
    {
        var array = new int[8];
        Array.Fill(array, x, 1, 5);
        return array[0] + array[1] + array[5] + array[6];
    }

    public static int NestedFill(int x)
    {
        var array = new Pair[8];
        var owner = new Child { X = x };
        Array.Fill(array, new Pair { A = owner, B = owner }, 1, 5);
        return array[1].A.X + array[5].B.X;
    }
}
