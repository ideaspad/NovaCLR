using System;

namespace Boxed;

public static class Cases
{
    public static int Left(int x)
    {
        object a = x > 0 ? x : "s";
        return a is int ? 1 : 0;
    }

    public static int Right(int x)
    {
        object a = x > 0 ? "s" : x;
        return a is string ? 1 : 0;
    }

    public static int Numbers(int x)
    {
        object a = x > 0 ? (object)(long)x : x;
        return a is long ? 1 : 0;
    }

    public static int Enums(int x)
    {
        object a = x > 0 ? DayOfWeek.Monday : DateTimeKind.Local;
        return a is DateTimeKind ? 1 : 0;
    }

    public static void Bound(int? maybe, ReadOnlySpan<char> buffer) { }
}
