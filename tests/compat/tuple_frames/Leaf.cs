using System;
using System.Runtime.CompilerServices;

namespace Transfer;

public static class Selection
{
    public static T Pick<T>(T first, T second, int flag)
#if STRICT
        where T : struct, Enum
#else
        where T : struct, ITuple
#endif
    {
        T selected;
        if (flag > 0) selected = first;
        else selected = second;
        return selected;
    }

    public static int Count<T>(int n) where T : struct => n + 1;

    public static T Check<T>(T first, T second, int flag)
        where T : struct, IEquatable<T>, IComparable<T>, ITuple => flag == 0 ? first : second;
}

public static class Holder<T> where T : struct
{
    public static (T, U, T) Explicit<U>((T, U, T) left, (T, U, T) right, int flag) where U : struct
    {
        (T, U, T) selected;
        if (flag > 0) selected = left;
        else selected = right;
        return selected;
    }

    public static (T, T) Direct((T, T) first, (T, T) second, int flag) => flag == 0 ? first : second;

    public static (T, U) Mixed<U>((T, U) first, (T, U) second, int flag) where U : struct
    {
        (T, U) selected;
        if (flag > 0) selected = first;
        else selected = second;
        return selected;
    }

    public static ((T, U), T) Nested<U>(((T, U), T) first, ((T, U), T) second, int flag) where U : struct
    {
        ((T, U), T) selected;
        if (flag > 0) selected = first;
        else selected = second;
        return selected;
    }

    public static T Choose(T left, T right, int flag) => flag < 0 ? right : left;
}
