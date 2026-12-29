using System;

public struct Vec2
{
    public int X;
    public int Y;
    public Vec2(int x, int y) { X = x; Y = y; }
}

public sealed class BoxHolder
{
    public Vec2 Pos;
    public int Calls;
    public Vec2 Next(int a, int b)
    {
        Calls++;
        return new Vec2(a + Calls, b + Calls);
    }
}

public static class CSharp14StructAssign
{
    public static int NullCondStructField(int x)
    {
        int m = x & 15;
        BoxHolder? empty = null;
        var side = new BoxHolder();
        empty?.Pos = side.Next(10, 20);
        int zeroSide = side.Calls; // must be 0

        var live = new BoxHolder();
        live?.Pos = side.Next(m, 5);
        return zeroSide * 1000 + side.Calls * 100 + live.Pos.X * 10 + live.Pos.Y;
    }
}
